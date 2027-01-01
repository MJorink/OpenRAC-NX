//! The encrypted file of a profile. Its key is random and kept by the system (`system.rs`). A file
//! from an earlier launcher opens with its passphrase once, and its key is kept from then on.

use std::io::Write;
use std::path::Path;

use argon2::{Algorithm, Argon2, Params, Version};
use chacha20poly1305::{aead::Aead, KeyInit, XChaCha20Poly1305};
use ed25519_dalek::SigningKey;
use hmac::{Hmac, Mac};
use sha2::Sha256;
use zeroize::Zeroizing;

use super::{key_bytes, random, system, Device, Result};

const MAGIC: &[u8] = b"ORACKEY1";
const INVALID: &str = "locked";
const IO: &str = "failed";

/// What opens the encrypted file.
type Secret = Zeroizing<[u8; 32]>;

fn derive(passphrase: &str, salt: &[u8]) -> Result<Secret> {
    let mut key = Zeroizing::new([0u8; 32]);
    let params = Params::new(64 * 1024, 3, 1, None).map_err(|_| INVALID)?;
    Argon2::new(Algorithm::Argon2id, Version::V0x13, params)
        .hash_password_into(passphrase.as_bytes(), salt, &mut *key)
        .map_err(|_| INVALID)?;
    Ok(key)
}

impl Device {
    /// Writes the encrypted file and keeps its key.
    pub(super) fn save(&self, path: &Path) -> Result<()> {
        let secret = Zeroizing::new(random::<32>()?);
        let file = self.seal(path, &random::<16>()?, &secret)?;
        system::remember(path, &secret[..], Some(file))
    }

    fn seal(&self, path: &Path, salt: &[u8; 16], secret: &Secret) -> Result<tempfile::NamedTempFile> {
        let nonce = random::<24>()?;
        let mut plain = Zeroizing::new(Vec::with_capacity(64 + self.certificate.len()));
        plain.extend(self.key.as_bytes());
        plain.extend(key_bytes(&self.root)?);
        plain.extend(self.certificate.as_bytes());
        let sealed =
            XChaCha20Poly1305::new((&**secret).into()).encrypt((&nonce).into(), plain.as_slice()).map_err(|_| IO)?;
        stage(path, &[MAGIC, salt, &nonce, &sealed])
    }

    /// Opens the file with the key the system keeps.
    pub(super) fn resume(path: &Path) -> Result<Self> {
        let secret = Zeroizing::new(system::load(path)?.as_slice().try_into().map_err(|_| INVALID)?);
        Self::decrypt(&Self::read_sealed(path)?, &secret)
    }

    /// Opens a file from an earlier launcher, and never asks for its passphrase again.
    pub(super) fn unlock(path: &Path, passphrase: &str) -> Result<Self> {
        let bytes = Self::read_sealed(path)?;
        let secret = derive(passphrase, &bytes[8..24])?;
        let device = Self::decrypt(&bytes, &secret)?;
        system::remember(path, &secret[..], None)?;
        Ok(device)
    }

    fn read_sealed(path: &Path) -> Result<Vec<u8>> {
        if std::fs::metadata(path).map_err(|_| INVALID)?.len() > 8192 {
            return Err(INVALID.into());
        }
        let bytes = std::fs::read(path).map_err(|_| INVALID)?;
        if !(128..=8192).contains(&bytes.len()) || !bytes.starts_with(MAGIC) {
            return Err(INVALID.into());
        }
        Ok(bytes)
    }

    fn decrypt(bytes: &[u8], secret: &Secret) -> Result<Self> {
        let plain = Zeroizing::new(
            XChaCha20Poly1305::new((&**secret).into())
                .decrypt(bytes[24..48].try_into().map_err(|_| INVALID)?, &bytes[48..])
                .map_err(|_| INVALID)?,
        );

        let key = SigningKey::from_bytes(plain[..32].try_into().map_err(|_| INVALID)?);
        let root = hex::encode(&plain[32..64]);
        let certificate = std::str::from_utf8(&plain[64..]).map_err(|_| INVALID)?.to_owned();
        Ok(Self { key, root, certificate })
    }
}

/// Replaces the file at `path` with `parts`, whole or not at all.
pub(super) fn write(path: &Path, parts: &[&[u8]]) -> Result<()> {
    stage(path, parts)?.persist(path).map_err(|_| IO)?;
    Ok(())
}

fn stage(path: &Path, parts: &[&[u8]]) -> Result<tempfile::NamedTempFile> {
    let parent = path.parent().ok_or(IO)?;
    std::fs::create_dir_all(parent).map_err(|_| IO)?;
    let mut file = tempfile::NamedTempFile::new_in(parent).map_err(|_| IO)?;
    for bytes in parts {
        file.write_all(bytes).map_err(|_| IO)?;
    }
    file.as_file().sync_all().map_err(|_| IO)?;
    Ok(file)
}

impl Device {
    fn code_cipher(&self) -> Result<XChaCha20Poly1305> {
        let mut mac = Hmac::<Sha256>::new_from_slice(self.key.as_bytes()).map_err(|_| IO)?;
        mac.update(b"openrac-code-v1");
        mac.update(self.root.as_bytes());
        let key = Zeroizing::new(<[u8; 32]>::from(mac.finalize().into_bytes()));
        Ok(XChaCha20Poly1305::new((&*key).into()))
    }

    /// Keeps the profile's code on this device, so that the player can read it again. It is empty for
    /// a profile entered with recovery words.
    pub(super) fn save_code(&self, vault: &Path, code: &str) -> Result<()> {
        let nonce = random::<24>()?;
        let sealed = self.code_cipher()?.encrypt((&nonce).into(), code.as_bytes()).map_err(|_| IO)?;
        write(&vault.with_extension("code"), &[&nonce, &sealed])
    }

    /// Returns what `save_code` kept, None when it never did.
    pub(super) fn code(&self, vault: &Path) -> Option<Zeroizing<String>> {
        let bytes = std::fs::read(vault.with_extension("code")).ok()?;
        let (nonce, sealed) = bytes.split_at_checked(24)?;
        let plain = Zeroizing::new(self.code_cipher().ok()?.decrypt(nonce.try_into().ok()?, sealed).ok()?);
        std::str::from_utf8(&plain).ok().map(|text| Zeroizing::new(text.to_owned()))
    }
}

impl Device {
    /// Keep the cosmetic profile beside this device's encrypted key, isolated from other accounts.
    pub(crate) fn career_path(&self, vault: &Path) -> std::path::PathBuf {
        vault.with_extension(format!("{}.rac3", self.id()))
    }

    /// Seal only the game's 256 opaque career bytes. Derivation and storage stay inside the launcher.
    pub(crate) fn career(&self, vault: &Path, request: &str) -> Result<String> {
        let path = self.career_path(vault);
        let mut mac = Hmac::<Sha256>::new_from_slice(self.key.as_bytes()).map_err(|_| IO)?;
        mac.update(b"openrac-rac3-career-v1");
        mac.update(self.root.as_bytes());
        let key = Zeroizing::new(<[u8; 32]>::from(mac.finalize().into_bytes()));
        let cipher = XChaCha20Poly1305::new((&*key).into());
        if request == "read" {
            let bytes = match std::fs::read(path) {
                Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok("empty".into()),
                Ok(data) if data.len() == 24 + 256 + 16 => data,
                _ => return Err(INVALID.into()),
            };
            let plain =
                cipher.decrypt(bytes[..24].try_into().map_err(|_| INVALID)?, &bytes[24..]).map_err(|_| INVALID)?;
            return Ok(hex::encode(plain));
        }
        let mut bytes = [0; 256];
        hex::decode_to_slice(request, &mut bytes).map_err(|_| INVALID)?;
        let nonce = random::<24>()?;
        let sealed = cipher.encrypt((&nonce).into(), &bytes[..]).map_err(|_| IO)?;
        write(&path, &[&nonce, &sealed])?;
        Ok("saved".into())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A file as the launchers before the code wrote it.
    fn seal_with(device: &Device, path: &Path, passphrase: &str) {
        let salt = [7; 16];
        device.seal(path, &salt, &derive(passphrase, &salt).unwrap()).unwrap().persist(path).unwrap();
    }

    #[test]
    fn a_saved_profile_opens_by_itself_and_only_its_own_file() {
        let folder = tempfile::tempdir().unwrap();
        let path = folder.path().join("player.key");
        let device = Device::new("ab".repeat(32)).unwrap();
        device.save(&path).unwrap();
        assert_eq!(Device::resume(&path).unwrap().id(), device.id());
        let bytes = std::fs::read(&path).unwrap();
        assert!(!bytes.windows(32).any(|part| part == device.key.as_bytes()));
        let mut altered = bytes.clone();
        altered[88] ^= 1;
        std::fs::write(&path, altered).unwrap();
        assert!(Device::resume(&path).is_err());
        std::fs::write(&path, bytes).unwrap();
        system::forget(&path).unwrap();
        assert!(Device::resume(&path).is_err());
    }

    #[test]
    fn a_passphrase_is_asked_for_once() {
        let folder = tempfile::tempdir().unwrap();
        let path = folder.path().join("player.key");
        let device = Device::new("ee".repeat(32)).unwrap();
        seal_with(&device, &path, "test-only passphrase");
        assert!(Device::resume(&path).is_err());
        assert!(Device::unlock(&path, "wrong").is_err());
        assert_eq!(Device::unlock(&path, "test-only passphrase").unwrap().id(), device.id());
        assert_eq!(Device::resume(&path).unwrap().id(), device.id());
        system::forget(&path).unwrap();
    }

    #[test]
    fn the_code_is_readable_only_with_the_devices_key() {
        let folder = tempfile::tempdir().unwrap();
        let path = folder.path().join("player.key");
        let device = Device::new("ab".repeat(32)).unwrap();
        assert!(device.code(&path).is_none());
        device.save_code(&path, "ABCD-EFGH-JKLM-NPQR").unwrap();
        assert_eq!(device.code(&path).unwrap().as_str(), "ABCD-EFGH-JKLM-NPQR");
        assert!(!std::fs::read(path.with_extension("code")).unwrap().windows(4).any(|part| part == b"ABCD"));
        assert!(Device::new("ab".repeat(32)).unwrap().code(&path).is_none());
    }

    #[test]
    fn a_career_survives_a_round_trip() {
        let folder = tempfile::tempdir().unwrap();
        let vault = folder.path().join("player.key");
        let device = Device::new("aa".repeat(32)).unwrap();
        assert_eq!(device.career(&vault, "read").unwrap(), "empty");
        let bytes = "5a".repeat(256);
        assert_eq!(device.career(&vault, &bytes).unwrap(), "saved");
        assert!(device.career(&vault, "00").is_err());
        assert_eq!(device.career(&vault, "read").unwrap(), bytes);
        let path = device.career_path(&vault);
        let mut file = std::fs::read(&path).unwrap();
        assert!(!file.windows(32).any(|part| part == [0x5a; 32]));
        file[30] ^= 1;
        std::fs::write(path, file).unwrap();
        assert!(device.career(&vault, "read").is_err());
    }
}
