# Adds .fallback.{macos,templates-macos,templates-ios} to the latest release's data when that release lacks them,
# taken from the newest earlier release in $all[0] that has them. A combined export-templates .tpz held macOS and iOS
# only in builds that had Mac runners, which also shipped a macOS editor zip.
def editor: test("-macos-(universal-)?([0-9a-f]{8}|[0-9]+\\.[0-9]+\\.[0-9]+)\\.zip$");
def combined: test("export-templates-([0-9a-f]{8}|[0-9]+\\.[0-9]+\\.[0-9]+)\\.tpz$");
def own($p): test("export-templates-" + $p + "-([0-9a-f]{8}|[0-9]+\\.[0-9]+\\.[0-9]+)\\.tpz$");
def split: test("export-templates-(web|android|macos|ios)-");
def has_editor: any(.assets[].name; editor);
def tpl($p): (first(.assets[] | select(.name | own($p))) // null)
  // (if has_editor and (any(.assets[].name; split) | not) then first(.assets[] | select(.name | combined)) // null else null end);
def edz: first(.assets[] | select(.name | editor)) // null;
def from(f): first($all[0][] | select(.draft | not) | . as $r | (f) | select(. != null) | {tag: $r.tag_name, name, size, browser_download_url}) // null;
. as $l
| .fallback = ({
    "macos": (if ($l | edz) then null else from(edz) end),
    "templates-macos": (if ($l | tpl("macos")) then null else from(tpl("macos")) end),
    "templates-ios": (if ($l | tpl("ios")) then null else from(tpl("ios")) end)
  } | with_entries(select(.value != null)))
