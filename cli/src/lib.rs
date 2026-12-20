pub mod crypto;
pub mod link;
pub mod pins;
pub mod senser;
pub mod usb;
pub mod vlk;

use pins::{all_bodies, find_body, find_body_by_usb_product, plan_for, BodyBundle};
use senser::{GuardedSession, Transport};
use std::env;
use std::fs;
use std::path::PathBuf;

pub fn cache_path() -> Option<PathBuf> {
    #[cfg(unix)]
    if let Ok(sudo_user) = env::var("SUDO_USER") {
        if !sudo_user.is_empty() && sudo_user != "root" {
            let p = if cfg!(target_os = "macos") {
                PathBuf::from("/Users").join(&sudo_user)
            } else {
                PathBuf::from("/home").join(&sudo_user)
            };
            if p.is_dir() {
                return Some(p.join(".cache/voidsony/last_result.sha256"));
            }
        }
    }
    let home = env::var_os("HOME").or_else(|| env::var_os("USERPROFILE"))?;
    Some(PathBuf::from(home).join(".cache/voidsony/last_result.sha256"))
}

pub fn load_cached_sha() -> Option<String> {
    let p = cache_path()?;
    let s = fs::read_to_string(p).ok()?.trim().to_string();
    if s.len() == 64 && s.chars().all(|c| c.is_ascii_hexdigit()) {
        Some(s)
    } else {
        None
    }
}

pub fn save_cached_sha(sha: &str) {
    if let Some(p) = cache_path() {
        if let Some(parent) = p.parent() {
            let _ = fs::create_dir_all(parent);
        }
        let _ = fs::write(p, format!("{sha}\n"));
    }
}

pub fn resolve_live_body(explicit: Option<&str>) -> Result<&'static BodyBundle, String> {
    if let Some(q) = explicit {
        return find_body(q);
    }
    if let Ok(devs) = usb::list_sony_devices() {
        let mut matched: Vec<&'static BodyBundle> = devs
            .iter()
            .filter_map(|d| find_body_by_usb_product(&d.product))
            .collect();
        matched.dedup_by_key(|b| b.id);
        if matched.len() == 1 {
            return Ok(matched[0]);
        }
    }
    let ids: Vec<&str> = all_bodies().iter().map(|b| b.id).collect();
    Err(format!(
        "could not auto-detect camera model over USB. Specify `--body <id>` (supported: {}).",
        ids.join(", ")
    ))
}

pub fn run_plan_with_log<F>(
    body: &'static BodyBundle,
    action: &str,
    tr: &mut dyn Transport,
    mut clear_sha: Option<String>,
    save_cache: bool,
    is_sim: bool,
    mut on_log: F,
) -> Result<(), String>
where
    F: FnMut(&str),
{
    let plan = plan_for(body, action)?;
    let mut session = if is_sim {
        GuardedSession::open_for_sim(tr)?
    } else {
        GuardedSession::open(tr)?
    };
    let total = plan.len();
    for (idx, step) in plan.iter().enumerate() {
        on_log(&format!(
            "[{}/{}] {}/{} — {} ({} B, sha256 {}...)",
            idx + 1,
            total,
            body.id,
            step.key,
            step.what,
            step.bytes.len(),
            &step.sha256[..12]
        ));
        let outcome = session.run_step(*step, clear_sha.as_deref())?;
        if save_cache {
            save_cached_sha(&outcome.result_sha);
        }
        clear_sha = Some(outcome.result_sha);
        if !outcome.ok {
            on_log(&format!("      FAIL: {}", outcome.summary));
            return Err(format!("step {} stopped: {}", step.key, outcome.summary));
        }
        on_log(&format!("      OK: {}", outcome.summary));
        if matches!(action, "check" | "recon" | "state" | "state-recon") {
            for line in outcome.result_text.trim_end().lines() {
                on_log(&format!("      | {line}"));
            }
        }
    }
    Ok(())
}
