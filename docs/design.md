# Design

What kapc is for, and the rules that decide how something is built. They are for whoever changes it.

**Using a computer from another one, wherever both are, comes first.** Everything else can wait, be late or fail without disturbing that.

## People

- **The person at a computer decides.** Nothing is seen, heard or used there before they allow it. They can take back each part at any time, and that holds at once.
- **Everyone can see what is going on.** Whoever uses a computer, and how, is shown there while it happens.
- **Say what is wrong and what helps.** Something that is slow, lost or refused is never silent, and a message names the next step.
- **No account.** Two computers need each other and nothing else. A server only helps them to meet, cannot read anything, can be replaced by your own, and is not needed where they reach each other.

## State

- **Each fact has one owner.** Everything else is worked out from the facts and not kept a second time. [`rights.hpp`](../session/include/session/rights.hpp) is an example. It says what someone may do here now, from the few things that decide it.
- **Name the states.** If only some combinations of flags make sense, they are one type with a name for each.
- **Test the rule for every state**, such as "taking something away never gives anything", and not only the examples that someone thought of.

## Networks

- **Assume the worst of them.** Packets get lost, come late, twice, or by another way. Addresses change, routers forget, and computers sleep. Each of these is usual and not an error.
- **Try all ways at once, and keep the best.** Moving from one to another does not end a session.
- **What someone does goes first.** Input goes before sound, sound before pictures, and pictures before files.
- **Old pictures are worthless, and old keys are not.** Drop the first, keep the second in order, and tell the person if anything they did was lost.

## Systems

- **The same everywhere.** Keys are passed on by where they are on the keyboard, so the other computer's own layout decides what they mean. What one system cannot do is written down in [macOS, Windows and Linux](systems.md).
- **Keep what is different in small files**, behind an interface that says what is wanted and not how.
- **Ask a system only for what is needed**, and when it is needed.

## Changes

- **Measure the whole way**, from the key to the picture, before and after. A faster part that does not help the whole is not kept.
- **Fix the cause.** A test shows the kind of problem, with other numbers than those of the day it was found.
- **A number needs a reason**, which its name or a comment gives.
- **Take what is good from others**, and say where it is from.
- **Small beats complete.** Leave out what nobody needs yet.
