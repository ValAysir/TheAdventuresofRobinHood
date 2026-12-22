# Decisions made while building the HD renderer

Made on the user's behalf during the build, with what each costs if it was wrong. All can be changed.

| Decision | Why | If wrong |
|---|---|---|
| Art pack is given to `SceneDraw` with `setArtPack` | Smallest interface change | Rename |
| Old and new pictures are compared inside one run | Runs follow the real clock, so two never match | It first covered only characters at rest, which hid the same-spot fault |
| `artpack_test` writes its own PNGs | No new dependency | None |
| Playing on the PC and Deck is left to the user | Needs their machines | None |
| Work on branch `hd-renderer`, no separate worktree | A worktree would record paths Windows can't use | None |
| Marker beam skipped when its character is above the view | The game froze there | A missing beam above the view |
| A rider who has just mounted closes the gap over 0.22 s | "Mount + offset" would make them jump | Rider slightly off the mount for 0.22 s |
| Pixels the renderer can't explain are drawn last | As the classic renderer does | Stray pixels if characters are misordered (fixed) |
| `SceneDraw::draw` has an extra `extras` parameter | The planned signature couldn't pass them | None |
| No graphics acceleration: old drawing | The new stage took about 70 ms a frame there | Such PCs miss the new drawing |
| Frame timing rule replaced (plan's 75% rule) | The plan's rule could halve the frame rate | Up to 12 ms more input delay; `MIN_GAME_SECONDS` in `pacing.h` |
| Displays up to 240 Hz drawn at their own rate | 165 and 240 Hz screens were uneven | More processor use there |
| Save thumbnails taken every 0.5 s, not every 30 frames | Same rate on every display | None |
| Missing pack files aren't logged | A half-finished pack is normal | A misnamed file is harder to spot |
| Small extra functions and an `rh_machine` library kept | All are used | None |
| HD art kept across a quick load | Old art flashed on every load | Stale art after a load (tested) |
| Sample art kept outside git, made separately | It is test art | None |
| Sample stops at walking, running and idle poses | The style isn't chosen yet | Robin is pixel art in other poses |
| Characters on one spot follow the game's own order | Matches the original exactly | Two overlapping people swap places |
| Unused `Widescreen::compose` removed | Nothing calls it | Restore from git |
| The window still opens at 4:3 | The user's choice | New drawing needs F11 |

## Small things left as they are

* `scene.cpp` repeats `renderWorld`'s drawing rules; the pixel tests catch any drift.
* A boarding rider's depth can change up to 0.22 s early.
* `Glide::setEnabled` off then on without a frame between keeps old positions (nothing does that in play).
* A rider who stays put while the mount moves may use an old cell for depth.
* No committed test forces a graphics failure; those paths were forced by hand.
* On Linux, changing the display's refresh rate in mid-game may not be noticed until a restart.
* Heights of 128 or more would sort differently from the original; not seen in play.
* An edited PNG may not show until the game is restarted.
