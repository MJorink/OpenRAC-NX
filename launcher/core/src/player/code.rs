//! The profile code: sixteen letters and digits that are the whole account. The player writes them
//! down once, and they bring the profile to any device.
//!
//! Every key of the account comes from the code, so nothing else has to be kept. Profiles from
//! before the code have 24 recovery words, which are read here too.
use argon2::{Algorithm, Argon2, Params, Version};
use bip39::{Language, Mnemonic};
use ed25519_dalek::SigningKey;
use hmac::{Hmac, KeyInit, Mac};
use sha2::Sha256;
use zeroize::Zeroizing;

use super::{random, Result};

/// Letters and digits nobody mistakes for one another: no 0, 1, I or O.
const SIGNS: &[u8; 32] = b"23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
const LENGTH: usize = 16;
const WORDS: usize = 24;
/// What a code or words that cannot be right are refused with.
pub(super) const WRONG: &str = "code";

/// Returns a new code, as it is written: four groups of four.
pub(super) fn make() -> Result<Zeroizing<String>> {
    let bytes = Zeroizing::new(random::<LENGTH>()?);
    let signs = Zeroizing::new(bytes.iter().map(|byte| char::from(SIGNS[usize::from(byte % 32)])).collect::<String>());
    Ok(written(&signs))
}

fn written(signs: &str) -> Zeroizing<String> {
    let mut text = Zeroizing::new(String::with_capacity(LENGTH + 3));
    for (place, sign) in signs.chars().enumerate() {
        if place > 0 && place % 4 == 0 {
            text.push('-');
        }
        text.push(sign);
    }
    text
}

/// Every key of an account.
pub(super) struct Secret {
    seed: Zeroizing<[u8; 32]>,
    /// The code as it is written. None for an account from recovery words.
    pub code: Option<Zeroizing<String>>,
}

impl Secret {
    /// Reads what the player typed: a code with or without its dashes, or 24 recovery words. What
    /// follows the words is the extra passphrase some players gave them.
    pub fn read(text: &str) -> Result<Self> {
        let signs = Zeroizing::new(
            text.to_ascii_uppercase().chars().filter(|sign| !matches!(sign, '-' | ' ')).collect::<String>(),
        );
        if signs.len() == LENGTH && signs.bytes().all(|sign| SIGNS.contains(&sign)) {
            return Ok(Self { seed: stretch(&signs)?, code: Some(written(&signs)) });
        }
        let mut words = Zeroizing::new(String::with_capacity(text.len()));
        let mut rest = text;
        for i in 0..WORDS {
            let part = rest.trim_start();
            if part.is_empty() {
                return Err(WRONG.into());
            }
            // After the last word only one separator belongs to the words.
            let (word, tail) = part.split_once(char::is_whitespace).unwrap_or((part, ""));
            if i > 0 {
                words.push(' ');
            }
            words.push_str(word);
            rest = tail;
        }
        words.make_ascii_lowercase();
        let phrase = Mnemonic::parse_in(Language::English, words.as_str()).map_err(|_| WRONG)?;
        let long = Zeroizing::new(phrase.to_seed(rest));
        let mut seed = Zeroizing::new([0; 32]);
        seed.copy_from_slice(&long[..32]);
        Ok(Self { seed, code: None })
    }

    /// The key that names the account. Only it can register the account, or take it back.
    pub fn root(&self) -> SigningKey {
        SigningKey::from_bytes(&self.seed)
    }

    /// The account's first device, which is no device: whoever has the code can be it, and let a
    /// real one in without signing the others out.
    pub fn helper(&self) -> SigningKey {
        SigningKey::from_bytes(&self.derive(b"openrac-code-device-v1"))
    }

    /// The key of the lists the hub keeps for the player and cannot read.
    pub fn lists(&self) -> Zeroizing<String> {
        Zeroizing::new(hex::encode(*self.derive(b"openrac-code-lists-v1")))
    }

    fn derive(&self, purpose: &[u8]) -> Zeroizing<[u8; 32]> {
        let mut mac = Hmac::<Sha256>::new_from_slice(&*self.seed).expect("HMAC accepts a 32-byte key");
        mac.update(purpose);
        Zeroizing::new(mac.finalize().into_bytes().into())
    }
}

/// Turns the code's 80 bits into a key. The work makes trying codes against the public list of
/// accounts hopeless.
fn stretch(signs: &str) -> Result<Zeroizing<[u8; 32]>> {
    let failed = "failed";
    let mut seed = Zeroizing::new([0; 32]);
    let params = Params::new(64 * 1024, 3, 1, None).map_err(|_| failed)?;
    Argon2::new(Algorithm::Argon2id, Version::V0x13, params)
        .hash_password_into(signs.as_bytes(), b"openrac-profile-code-v1", &mut *seed)
        .map_err(|_| failed)?;
    Ok(seed)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::player::public;

    #[test]
    fn a_code_reads_back_however_it_is_typed() {
        let code = make().unwrap();
        assert_eq!(code.len(), 19);
        let one = Secret::read(&code).unwrap();
        let typed = Secret::read(&code.replace('-', " ").to_ascii_lowercase()).unwrap();
        assert_eq!(public(&one.root()), public(&typed.root()));
        assert_eq!(typed.code.unwrap(), code);
        assert_eq!(Secret::read(&code.replace('-', "")).unwrap().code.unwrap(), code);
        assert_ne!(public(&one.root()), public(&one.helper()));
        assert_ne!(public(&one.root()), public(&Secret::read(&make().unwrap()).unwrap().root()));
    }

    /// A code written down today must open the same account for ever.
    #[test]
    fn the_keys_of_a_code_never_change() {
        let secret = Secret::read("ABCD-EFGH-JKLM-NPQR").unwrap();
        let keys = [public(&secret.root()), public(&secret.helper()), secret.lists().to_string()];
        assert_eq!(keys, include_str!("code.txt").lines().collect::<Vec<_>>().as_slice());
    }

    #[test]
    fn what_is_no_code_is_refused() {
        assert!(Secret::read(&("abandon ".repeat(23) + "misspelled")).is_err());
        assert!(Secret::read(&("abandon ".repeat(24))).is_err());
        for text in [
            "",
            "ABCD-EFGH-JKLM-NPQ",
            "ABCD-EFGH-JKLM-NPQ0",
            "ABCD-EFGH-JKLM-NPQO",
            "ABCD-EFGH-JKLM-NPQ1",
            "ABCD-EFGH-JKLM-NPQI",
            "abandon abandon",
            "ABCD-EFGH-JKLM-NPQRS",
        ] {
            assert!(Secret::read(text).is_err_and(|error| error == WRONG), "{text}");
        }
    }

    #[test]
    fn recovery_words_open_the_account_they_always_did() {
        // The public BIP39 test vector for 256 zero bits.
        let words = "abandon ".repeat(23) + "art";
        let start = include_str!("../../tests/paper-start.txt").trim();
        let secret = Secret::read(&words.replace("abandon ", "  AbAndOn   ")).unwrap();
        assert_eq!(Some(public(&secret.root()).as_str()), start.split(':').nth(1));
        assert!(secret.code.is_none());
        let extra = Secret::read(&format!("{words} my own")).unwrap();
        assert_ne!(public(&extra.root()), public(&secret.root()));
    }

    #[test]
    fn only_the_spaces_between_recovery_words_are_folded() {
        let phrase = Mnemonic::from_entropy(&[0; 32]).unwrap();
        let words = phrase.to_string().replace(' ', " \t  ");
        let extra = "  my  own\tpassphrase  ";
        let secret = Secret::read(&format!("  {words} {extra}")).unwrap();
        assert_eq!(&secret.seed[..], &phrase.to_seed(extra)[..32]);
    }
}
