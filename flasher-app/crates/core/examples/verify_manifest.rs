// SPDX-License-Identifier: GPL-3.0-or-later
//! Debugging only: the application must use compiled-in keys.
use discfw_flasher_core::manifest;
use ed25519_dalek::{VerifyingKey, pkcs8::DecodePublicKey};
fn main() {
    let args: Vec<_> = std::env::args().collect();
    if args.len() != 4 {
        eprintln!("usage: verify_manifest FILE INSTALLED_SEQ PUBKEY_FILE");
        std::process::exit(1)
    }
    let result = (|| {
        let text = std::fs::read(&args[1]).map_err(|_| "arg")?;
        let seq = args[2].parse().map_err(|_| "arg")?;
        let pem = std::fs::read_to_string(&args[3]).map_err(|_| "arg")?;
        let key = VerifyingKey::from_public_key_pem(&pem)
            .map_err(|_| "arg")?
            .to_bytes();
        manifest::verify(&text, seq, &[key])
    })();
    match result {
        Ok(_) => println!("ok"),
        Err(e) => {
            println!("{e}");
            std::process::exit(if e == "downgrade" { 3 } else { 1 })
        }
    }
}
