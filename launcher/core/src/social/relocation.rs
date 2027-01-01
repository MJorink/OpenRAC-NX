//! Finds the friends whose account moved to another hub, by the address their own key signed.
use serde::Deserialize;
use std::collections::BTreeMap;

use super::{decode, details, profile, Device, Hub, Info, Local, Result, Roster, INVALID};
use crate::{
    multiplayer::{endpoint, normalize},
    player::{checked, key_bytes},
};

fn route<'a>(text: &'a str, key: &str) -> Result<(u64, &'a str, &'a str)> {
    let (body, sig) = text.rsplit_once('|').ok_or(INVALID)?;
    let fields = body.split('|').collect::<Vec<_>>();
    let ["openrac-route-v1", root, version, hub, device, address] = fields[..] else { return Err(INVALID.into()) };
    key_bytes(hub)?;
    key_bytes(device)?;
    let revision = version.parse::<u64>().map_err(|_| INVALID)?;
    if root != key
        || !(1..100_000_000_000_000_000).contains(&revision)
        || normalize(address)? != address
        || !checked(root, body, sig)
    {
        return Err(INVALID.into());
    }
    Ok((revision, hub, address))
}

pub(crate) fn features(hub: &Hub<'_>) -> Result<(String, u64)> {
    let text = hub.ask("home:features", "")?;
    let fields = text.split(',').collect::<Vec<_>>();
    let ["4", key, time] = fields[..] else { return Err("This home doesn't support moves.".into()) };
    key_bytes(key)?;
    Ok((key.to_owned(), time.parse().map_err(|_| INVALID)?))
}

#[derive(Deserialize)]
struct Visit {
    routes: BTreeMap<String, String>,
    activity: BTreeMap<String, details::Activity>,
}

fn visit(hub: &Hub<'_>, d: &Device, keys: &[String], local: &mut Local, roster: &mut Roster) -> Result<()> {
    let address = crate::multiplayer::address(hub.host, hub.port);
    let (authority, time) = features(hub)?;
    if time > 999_999_999_999 {
        return Err(INVALID.into());
    }
    let signed = profile::command(d, "visit", time, &keys.join(","))?;
    let mut reply: Visit = decode(&hub.ask(&format!("home:{signed}"), "")?)?;
    for person in &mut roster.friends {
        let key = &person.root;
        if !keys.contains(key) {
            continue;
        }
        if let Some(record) = reply.routes.remove(key) {
            let (version, _, _) = route(&record, key)?;
            if local.routes.get(key).is_none_or(|old| route(old, key).is_ok_and(|(v, _, _)| version > v)) {
                local.routes.insert(key.clone(), record);
            }
        }
        if let Some(record) = local.routes.get(key) {
            let (_, target, home) = route(record, key)?;
            if home == address && target == authority {
                if let Some(activity) = reply.activity.remove(key) {
                    details::apply_activity(person, activity, time)?;
                }
            }
        }
    }
    Ok(())
}

pub(super) fn discover(d: &Device, info: &Info, local: &mut Local, roster: &mut Roster, due: bool) -> Result<()> {
    let keys = roster.friends.iter().filter(|p| p.verified).map(|p| p.root.clone()).collect::<Vec<_>>();
    local.routes.retain(|k, _| keys.contains(k));
    if due && !keys.is_empty() && info.features & 4 != 0 {
        for address in local.homes.clone() {
            let (host, port) = endpoint(&address)?;
            let hub = Hub::new(&host, port);
            for group in keys.chunks(20) {
                let _ = visit(&hub, d, group, local, roster);
            }
        }
    }
    Ok(())
}

#[test]
fn redirect_binds_revision_owner_authority_and_address() {
    let paper = Device::new("11".repeat(32)).unwrap();
    let body = format!("openrac-route-v1|{}|42|{}|{}|new:88", paper.id(), "12".repeat(32), "13".repeat(32));
    let record = format!("{body}|{}", paper.social_sign(&body));
    assert_eq!(route(&record, &paper.id()).unwrap().0, 42);
    assert!(route(&record, &"77".repeat(32)).is_err());
    assert!(route(&record.replace("new:88", "other:88"), &paper.id()).is_err());
    assert!(route(&record.replace("|42|", "|43|"), &paper.id()).is_err());
}
