# Changelog

Development milestones, not a claim of full validation. The project is based on Dolphin 26.08.3.

| Milestone | Changes |
|---|---|
| 0.1–0.3 | Vertical tabs, resizing, duplicate avoidance and cleanup, tab rendering |
| 0.4–0.5 | Persistent workspaces and icon buttons |
| 0.6–0.6.4 | Workspace icons, compact Places rail, overlay, opacity fix, animation and sizing |
| 0.7–0.7.2 | Pinned tabs, colors, visual groups, move between spaces, search and import/export |
| 0.8 | NeoDolphin identity, independent launcher/profile and D-Bus, global search and daily backups |
| 0.8.1 | Graphical workspace overview |
| 0.8.2 | Ctrl-drag organizational moves |
| 0.8.3 | Empty groups, group icons and ordering |
| 0.8.4 | Address locking for pinned tabs |
| 0.9 | Workspace appearance controls in overview; abandoned compact-tab-sidebar experiment excluded |
| 0.9.1 | Own icon and branding |
| 0.9.2 | Session validation and failure handling |
| 0.9.3 | Workspace-state test module and deterministic serialization |
| 0.9.4 | Documentation, preserved upstream README, bundled preview installer, initial licensing review |

## 1.0.0

- Standalone Fedora RPM with isolated profile and private libraries.
- Separate development D-Bus namespace and profile.
- Workspace rendering fixes, restored address locking, and regression tests.
- Hardened session import, workspace transfers and locked-tab navigation.
- Known limitations: see README and RPM build notes.
