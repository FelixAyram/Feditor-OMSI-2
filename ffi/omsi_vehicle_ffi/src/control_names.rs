//! What the cursor is over in the cab: the `[mouseevent]` of a switch in words.
//!
//! openOMSI finds them (`omsi_input::describe`): the text OMSI's own key assignment gives the trigger
//! (`Languages/ENG_key_*.olf`), or the trigger's name put into words. `control_names.tsv` has OMSI's texts in
//! other languages, from openOMSI's tables (`omsi-app/locales/app.yml`).

use crate::{cstr, global, guard, write_cstr};
use std::collections::HashMap;
use std::ffi::c_char;
use std::sync::OnceLock;

type Table = HashMap<String, Vec<&'static str>>;

/// The languages of the table, and its rows by their English text in small letters.
fn table() -> &'static (Vec<&'static str>, Table) {
    static T: OnceLock<(Vec<&'static str>, Table)> = OnceLock::new();
    T.get_or_init(|| {
        let mut lines = include_str!("control_names.tsv").lines();
        let langs = lines.next().unwrap_or("").split('\t').collect();
        (langs, lines.map(|l| l.split('\t').collect::<Vec<_>>()).map(|r| (r[0].to_lowercase(), r)).collect())
    })
}

/// An English text of OMSI's in `lang` ("es", "de"...); as it is where there is none.
fn in_language(english: &str, lang: &str) -> String {
    let (langs, rows) = table();
    let col = langs.iter().position(|l| *l == lang).unwrap_or(0);
    let find = |t: &str| rows.get(&t.to_lowercase()).and_then(|r| r.get(col)).filter(|t| !t.is_empty()).map(|t| t.to_string());
    if let Some(t) = find(english) {
        return t;
    }
    // (a second switch for the same job, the button outside: openOMSI adds that to the text)
    for suffix in [" (outside)", " 2"] {
        if let Some(t) = english.strip_suffix(suffix).and_then(find) {
            return t + suffix;
        }
    }
    english.to_string()
}

/// The name of a switch, for the trigger its `[mouseevent]` fires. Returns its length, 0 without one.
#[unsafe(no_mangle)]
pub extern "C" fn oo_control_name(event: *const c_char, lang: *const c_char, out: *mut c_char, cap: usize) -> usize {
    guard(0, || {
        let (Some(event), Some(g)) = (unsafe { cstr(event) }, global()) else { return 0 };
        let lang = unsafe { cstr(lang) }.unwrap_or("en");
        let english = omsi_input::describe::names(&g.root, "ENG").control(event);
        write_cstr(&in_language(&english, lang), out, cap)
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_switch_is_named_in_the_language_of_the_editor() {
        assert_eq!(in_language("Parking Brake On/Off", "es"), "Freno de estacionamiento (activar/desactivar)");
        assert_eq!(in_language("Parking Brake On/Off 2", "de"), "Feststellbremse ein/aus 2");
        assert_eq!(in_language("Parking Brake On/Off", "cs"), "Parking Brake On/Off");
        assert_eq!(in_language("Roof hatch", "es"), "Roof hatch");
        // (every row has all its languages)
        let (langs, rows) = table();
        assert!(rows.len() > 120 && rows.values().all(|r| r.len() == langs.len()));
    }
}
