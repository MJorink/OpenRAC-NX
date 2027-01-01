//! The player chooses a ranking hub independently of game and home addresses.
//! The game can only read ladders.
use super::{lookup, profile, Device, Hub, Result, INVALID};
use crate::multiplayer::endpoint;
use crate::online::OnlineGame;

fn time(hub: &Hub<'_>, d: &Device) -> Result<u64> {
    let info = lookup(hub, &d.root)?;
    if info.features & 2 == 0 || info.id == 0 {
        return Err("Choose a ranking hub that knows this player key.".into());
    }
    Ok(info.now)
}

pub(super) fn rank(address: &str, d: &Device, fields: &str, game: OnlineGame) -> Result<String> {
    if fields.len() > 48 || !fields.bytes().all(|b| b == b' ' || b.is_ascii_digit()) {
        return Err(INVALID.into());
    }
    let args =
        fields.split(' ').map(|s| s.parse::<u32>().map_err(|_| INVALID)).collect::<std::result::Result<Vec<_>, _>>()?;
    let [op, id, index, order, start, count] = args[..] else {
        return Err(INVALID.into());
    };
    if !(2..=4).contains(&op)
        || id > i32::MAX as u32
        || index >= 100
        || order > 1
        || start == 0
        || start > i32::MAX as u32
        || !(1..=32).contains(&count)
    {
        return Err(INVALID.into());
    }
    let (host, port) = endpoint(address)?;
    // Hubs from before Deadlocked know one ladder and no name for it.
    let named = if game == OnlineGame::Rac3 { fields.into() } else { format!("{fields} {}", game.id()) };
    let hub = Hub::new(&host, port);
    let command = profile::command(d, "rank", time(&hub, d)?, &named)?;
    let reply = hub.ask(&format!("home:{command}"), "")?;
    let bytes = hex::decode(&reply).map_err(|_| INVALID)?;
    if !valid(&bytes, op, count as usize) {
        return Err(INVALID.into());
    }
    Ok(reply)
}

fn valid(mut data: &[u8], op: u32, limit: usize) -> bool {
    if op == 4 {
        return data.len() == 8;
    }
    if data.len() < 5 {
        return false;
    }
    let n = usize::from(data[4]);
    if op == 2 {
        return n <= 9 && data.len() == 5 + n * 4;
    }
    if n > limit {
        return false;
    }
    data = &data[5..];
    for _ in 0..n {
        if data.len() < 15 {
            return false;
        }
        let length = usize::from(u16::from_be_bytes([data[12], data[13]]));
        if length > 32 || data.len() < 15 + length || !data[14..14 + length].iter().all(|b| (32..=126).contains(b)) {
            return false;
        }
        let values = usize::from(data[14 + length]);
        if values > 9 || data.len() < 15 + length + values * 4 {
            return false;
        }
        data = &data[15 + length + values * 4..];
    }
    data.is_empty()
}

#[test]
fn ladder_pages_have_exact_rows_and_no_trailing_bytes() {
    let mut page = vec![0, 0, 0, 1, 1];
    page.extend([0; 12]);
    page.extend([0, 1, b'A', 1, 0, 0, 0, 1]);
    assert!(valid(&page, 3, 1));
    for n in 0..page.len() {
        assert!(!valid(&page[..n], 3, 1));
    }
    page.push(1);
    assert!(!valid(&page, 3, 1));
    assert!(valid(&[0; 8], 4, 1));
    assert!(!valid(&[0; 8], 2, 1));
}
