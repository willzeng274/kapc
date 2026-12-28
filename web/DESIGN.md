# Design

For kapc.awz.run. Read it before changing the page. It belongs to the same family as [rekap](https://rekap.awz.run).

## Idea

Let an AI agent use your computer while you keep working. Two men row one boat, and both wear a blue cap, as Kap does. Below, anyone can try it on a small desktop, and read what the agent sends and gets back.

## Rules

1. **Try it before reading it.** The desktop in the middle says what kapc does. Words only say what it cannot show.
2. Real paintings in the public domain, with painter, title and year. No generated pictures.
3. Nothing lies on the painting, and nothing fades it.
4. One black button on each screen. Everything else is quiet.
5. Blue is Kap: its pointer, and giving something back to it. Nothing else is blue.
6. The small desktop has the same bar and the same words as the real one. It never does what kapc cannot do.
7. No cards, badges, labels above titles, gradients, glows or arrows on buttons. No rows of logos, and no numbers that nobody measured.
8. Say what is not done yet, in the same size as the rest.
9. Look at it at 390 × 844 and 1440 × 900, and with less motion, before calling it done.

## Colours

| | | Means |
| --- | --- | --- |
| Page | `#ffffff` | |
| Ink | `#1c1b1a` | Words, and the button |
| Quiet | `#6f6c66` | What explains them |
| Line | `#e6e3dd` | |
| Cap | `#2563a8` | Kap |
| Oar | `#c58a1f` | Kap waits for you |

The bar on the small desktop has the colours of the app, from `app/ui/qml/Theme.qml`. Behind it is the sky of the same painting.

## Letters

Schibsted Grotesk for everything.

## Voice

Say what happens, in words that someone understands the first time. No slogan that needs explaining. What the agent sends and hears on the page is in the format of the real `kapc-agent`, so change both together.

## Pictures

*The Biglin Brothers Racing*, Thomas Eakins, 1872. National Gallery of Art, Washington, CC0.

## Putting it online

It runs on AWZ as the app `kapc`. Cloudflare keeps the files for four hours, so raise the number after the `?` in every address when one of them changes.
