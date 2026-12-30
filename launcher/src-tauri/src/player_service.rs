//! The player's profile on Android, in a process of its own (LauncherLink.java). Android can end or
//! freeze the launcher behind a game, and the game needs the profile's answers as long as it runs.
//! The game binds this process, so the two live together.

use std::path::Path;
use std::sync::{Arc, LazyLock};

use jni::objects::{GlobalRef, JByteArray, JClass, JString, JValue};
use jni::{JNIEnv, JavaVM};
use openrac_launcher_core::launcher_log;
use openrac_launcher_core::player::{serve, Desk, VAULT};

static DESK: LazyLock<Arc<Desk>> = LazyLock::new(Arc::default);

/// The Java class. Threads made here cannot look it up by its name.
#[derive(Clone)]
struct Java {
    vm: Arc<JavaVM>,
    class: GlobalRef,
}

impl Java {
    fn call<T>(&self, run: impl FnOnce(&mut JNIEnv, &JClass) -> jni::errors::Result<T>) -> Option<T> {
        let mut env = self.vm.attach_current_thread().ok()?;
        let result = run(&mut env, <&JClass>::from(self.class.as_obj()));
        // A pending exception would end the process at the next call.
        if env.exception_check().unwrap_or(true) {
            let _ = env.exception_clear();
            return None;
        }
        result.ok()
    }

    /// Seals or opens the profile's key with Android's key store.
    fn vault(&self, seal: bool, data: &[u8]) -> Option<Vec<u8>> {
        self.call(|env, class| {
            let bytes = env.byte_array_from_slice(data)?;
            let args = [JValue::from(seal), JValue::from(&bytes)];
            let reply = JByteArray::from(env.call_static_method(class, "vault", "(Z[B)[B", &args)?.l()?);
            env.convert_byte_array(reply)
        })
    }

    /// Asks in the game's window. It waits for the player, so it has a thread of its own.
    fn ask(&self, server: &str) -> bool {
        self.call(|env, class| {
            let server = env.new_string(server)?;
            env.call_static_method(class, "ask", "(Ljava/lang/String;)Z", &[JValue::from(&server)])?.z()
        })
        .unwrap_or(false)
    }
}

fn start(env: &mut JNIEnv, class: &JClass, socket: &JString) -> Result<(), String> {
    let fail = |error: jni::errors::Error| error.to_string();
    let socket: String = env.get_string(socket).map_err(fail)?.into();
    let socket = Path::new(&socket);
    launcher_log::init(socket.parent().ok_or("no folder")?);
    let java = Java { vm: Arc::new(env.get_java_vm().map_err(fail)?), class: env.new_global_ref(class).map_err(fail)? };
    let vault = java.clone();
    let _ = VAULT.set(Box::new(move |seal, data| vault.vault(seal, data)));
    serve(&DESK, socket, move |server, reply| {
        let java = java.clone();
        std::thread::spawn(move || reply(java.ask(&server)));
    })
}

/// Starts the signer that the game finds at `socket`.
#[no_mangle]
pub extern "system" fn Java_dev_openrac_launcher_LauncherLink_serve<'a>(
    mut env: JNIEnv<'a>,
    class: JClass<'a>,
    socket: JString<'a>,
) {
    match start(&mut env, &class, &socket) {
        Ok(()) => launcher_log::line("online play: the profile is ready for the game"),
        Err(error) => launcher_log::line(&format!("online play: the game gets no profile: {error}")),
    }
}
