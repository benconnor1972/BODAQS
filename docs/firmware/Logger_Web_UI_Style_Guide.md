# Logger web UI style guide

Applies to the logger UI, not the separate analysis web app. The visual basis is
the [Design Language](../design/htmx-web-ui-migration.md#design-language) from the
original logger migration. Its htmx mechanisms are superseded by the
[SD-hosted UI design](../design/logger-sd-web-ui.md); its visual tokens remain.

## Shared appearance

- Use the documented five brand colours and semantic status colours through CSS
  custom properties. Keep the system font stack, 14px desktop type, 15px mobile
  type and 1.5 line height.
- Use the 4/8/12/16/24px spacing tokens for margins, padding and gaps. Zero is
  allowed directly; borders, corner radii and focus outlines are not spacing.
- Keep the dark navigation bar, pale-sky fieldsets, dark table headings and
  alternating table rows. Retain the 480px mobile breakpoint and stacked fields.
- Buttons and action links share button styling. Directory-name and ordinary
  navigation links remain links.
- Mark the current navigation page with `aria-current="page"` and the
  lavender-grey accent. Individual sensor editors belong to the Sensors tab.
- Highlight selected file rows, using lavender-grey for the selection indicator;
  do not rely on checkboxes alone. Update highlights on checkbox changes,
  paging and clearing selection.

## Feedback

| Meaning | Appearance | Usage |
| --- | --- | --- |
| Success | Green, `.alert-ok` | Confirmed save or completed operation |
| Warning | Yellow, `.alert-warn` | Constraints, pending application or restart requirements |
| Error | Red, `.alert-err` | Failed requests or lost connectivity |
| In progress | Pale-sky, `.alert-info` | Saving or working while a request is outstanding |

Do not show empty alerts. Hide page-specific notices until there is text. Put
each warning on its own line and render server/user text as text nodes. Use
`setNotice` for ordinary messages and save results.

Show **Saving…** for settings and sensor saves, and **Working…** for other
mutations. Retain progress until the operation and its follow-up update finish;
do not show success prematurely. Keep repeat mutations blocked while busy.
An uncertain outcome requires a normal page reload and result check; there is
no general state inspector.

## Web UI assets

The embedded assets/recovery page uses a small self-contained version of the
same palette, typography, spacing, button and status styles. It must not require
an SD stylesheet, JavaScript or a valid active bundle. Serve its style in small
chunks and keep it substantially smaller than the normal UI.

## User-directed presentation choices

The sensor list has no Output column. Individual sensor editors have no Saved
and effective state section. Local assignment labels remain physical AIN/GPIO,
I2C bus/address or UART descriptions; CAN wording stays scoped to CAN sensors.
Files use compact inline upload/folder forms, folder icons and a single header
checkbox to select the page or clear selection. There is no ZIP download option
or recording-format selector. Each protected-assets action is a button-styled
link to **Web UI assets**.
