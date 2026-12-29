# kapc.awz.run

The first screen pairs Thomas Eakins’s *The Biglin Brothers Racing* with a short description of kapc. The painting belongs to the National Gallery of Art, Washington (1872, CC0). Keep both rowers visible and the type on white below the painting. The demo is the primary link. GitHub sits beside it.

## Order

1. The painting, the name, one line.
2. Two computers to try. The laptop shows the other one.
3. Three programs: kapc, kaplet and kapc-agent, each with one sentence and what it looks like.
4. The agent at work, and what it gets to see.
5. Who may do what, and the four keys.
6. Where to get it, and what isn't tested.

**One or two sentences for each thing.** Everything longer is in the docs, and gets a link. All of it starts at the same left edge.

## Layout and type

Use Schibsted Grotesk, with monospace for commands and tool calls. Body text is 18 px with 1.5 line spacing. Major headings range from 32 to 46 px. The two demonstrations have up to 1080 px of space. Setup, sharing and building use a 936 px column, with longer paragraphs limited to 64ch.

The pairing and permission figures quote the app. Check `app/ui/qml/PairingDialog.qml`, `CodeCells.qml`, `RequestDialog.qml` and `Theme.qml` when updating them. Keep these static examples out of the tab order. Use the actual controls in the demos for interaction. Avoid feature grids, badges, decorative icons, gradients and glows.

| Colour | Use |
| --- | --- |
| `#ffffff` | Page |
| `#1c1b1a` | Text and primary action |
| `#6f6c66` | Supporting text |
| `#e6e3dd` | Rules and borders |
| `#2563a8` | Agent pointer, current step and affirmative app actions |
| `#c58a1f` | Inactive agent indicator |

Use the dark surfaces of the desktop app for the dialogs and session bar. The wallpaper in both demos comes from the sky in the painting.

## Maintenance

Check 390 × 844 and 1440 × 900. At 760 px and below the computers stack, the form moves above the draft and the transcript follows the explanation. The page and code samples should fit without horizontal scrolling. Test Tab and Shift+Tab, file acceptance and refusal, pause, takeover, Give back and replay. With reduced motion, show the completed note immediately, wait for Start demo and skip animated transitions.

Write in Canadian English and sentence case. Use situations that explain why a control matters. Keep the exact words of app controls and protocol responses. Check behaviour against the code and the platform notes before changing a claim.

Cloudflare caches assets for four hours. Increase the numeric query string wherever a changed asset is loaded, including CSS URLs and responsive image sources.
