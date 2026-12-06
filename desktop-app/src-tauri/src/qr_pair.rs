//! Clean-room QR pairing payload parser (#26, 0.5.0).
//! Format: `AB1:<device_id>:<device_pk_64hex>:<onetime_code_32hex>` (128-bit one-time code).
//! Pure Rust, zero external dependencies, never logs raw secrets.
use serde::Serialize;

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
pub struct QrPairingInfo {
    pub device_id: String,
    pub peer_pk_prefix: String,
    pub valid: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ParsedQrPairing {
    pub device_id: String,
    pub peer_pk: [u8; 32],
    pub code: [u8; 16],
}

fn parse_hex<const N: usize>(s: &str) -> Option<[u8; N]> {
    if s.len() != N * 2 {
        return None;
    }
    let mut out = [0u8; N];
    for (i, b) in out.iter_mut().enumerate() {
        *b = u8::from_str_radix(&s[2 * i..2 * i + 2], 16).ok()?;
    }
    Some(out)
}

pub fn parse_qr_payload(raw: &str) -> Result<ParsedQrPairing, String> {
    let trimmed = raw.trim();
    let parts: Vec<&str> = trimmed.split(':').collect();
    if parts.len() != 4 || parts[0] != "AB1" {
        return Err("Código QR no reconocido (se espera formato AB1 de AI Buddy).".into());
    }
    let dev_id = parts[1];
    if dev_id.is_empty()
        || dev_id.len() > 24
        || !dev_id
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || c == '-' || c == '_')
    {
        return Err("Identificador de aparato inválido en el código QR.".into());
    }
    let peer_pk = parse_hex::<32>(parts[2])
        .ok_or_else(|| "Clave pública del aparato incompleta en el código QR.".to_string())?;
    let code = parse_hex::<16>(parts[3])
        .ok_or_else(|| "Código de verificación de un solo uso inválido en el QR.".to_string())?;
    Ok(ParsedQrPairing {
        device_id: dev_id.to_string(),
        peer_pk,
        code,
    })
}

#[tauri::command]
pub fn qr_validate_payload(payload: String) -> Result<QrPairingInfo, String> {
    let parsed = parse_qr_payload(&payload)?;
    let prefix = ab_link::hex(&parsed.peer_pk[..4]);
    Ok(QrPairingInfo {
        device_id: parsed.device_id,
        peer_pk_prefix: format!("{prefix}..."),
        valid: true,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn qr_payload_parses_valid_and_rejects_bad() {
        let pk = "aa".repeat(32);
        let code = "bb".repeat(16);
        let raw = format!("AB1:ab0102030405:{pk}:{code}");
        let parsed = parse_qr_payload(&raw).unwrap();
        assert_eq!(parsed.device_id, "ab0102030405");
        assert_eq!(parsed.peer_pk, [0xAAu8; 32]);
        assert_eq!(parsed.code, [0xBBu8; 16]);

        assert!(parse_qr_payload("MK1:foo:bar").is_err());
        assert!(parse_qr_payload("AB1:bad id:00:00").is_err());
        assert!(parse_qr_payload(&format!("AB1:ab1:{}:{}", "zz".repeat(32), code)).is_err());
    }
}
