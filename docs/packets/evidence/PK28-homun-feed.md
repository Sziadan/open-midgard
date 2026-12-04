# Homunculus feeding result

The selected five-byte `022F` frame routes to `Zc_Feed_Pet` at `0x5A61C0`. A nonzero result byte at offset 2 sets session state 29. A zero result reads the 16-bit food ID at offset 3, formats message 591 with the item name, and sends the two selected notice routes with COLORREF `0x1E1EF5`. When the current homunculus actor exists, the handler sends actor message 21 with emotion 4.

The selected binary pushes `0x24F` at `0x5A63D1` and the notice color at `0x5A63FD` and `0x5A6414`. The replay checks the frame length, a nonzero success result, both notice routes and color, the actor message, and failure without an actor. All 164 application checks and 473 standalone checks passed.

The feed result's next consumer is the owned homunculus actor. `Ref/dhxj/MercenaryAI.cpp::Proc` waits for an attack or skill motion to finish, starts action 56 with loop motion, and clears the feed state after a three-second interval. The native C++ controller presents the same action and also defers while the client is in a casting state. At expiry it restores the actor's current state if the feed action is still playing. A newer movement or combat action retains ownership of its presentation.

The production replay verifies the selected success order, actor and mercenary isolation, attack, skill and cast deferral, expiry across a tick wrap, and a later movement. Deactivation, successful rest and map reset clear the feed state. A rejected or malformed rest leaves that state queued. Feed animation uses the actor controller independently of the status window and server hunger and intimacy updates.

[Companion status evidence](PK28-companion-status.md).

## Packaged Windows feed motion

The staged `37ede002` client used the isolated selected `20080910`
services with sound effects muted. The owner sent Lif to a nearby tile
so both sprites could be seen. Alt+R opened the Homunculus status
window. The driver clicked its Feed button and accepted the confirmation
once. The relay captured one `2d02000001` request and one
`2f02011902` success carrying item 537. The saved hunger rose from 40
to 50 and the one Pet Food was consumed.

The retained 59-frame capture uses the relay's monotonic clock to time
the `022F` reply. Lif displayed the feed motion and a music-note
bubble. The bubble cleared first. The feed pose was still visible 2.84
seconds after the reply, and the 3.09-second frame shows the same idle
pose as the later samples. The runtime replay separately checks the
exact three-second animation deadline.

The fixture output is in
`build-pk49-current/homunculus-feed-motion-37ede002-separated/`.
The executable SHA-256 is
`c10af8b3de283387b2d9c8801898c0a833d589d6abb42e9866c27a8d8d84fa0a`.
The SHA-256 values for `feed-result.json` and `feed-montage.png` are
`e2dc3069be719e0f0f91610e42333b8217dcdb21c608d6ecfbd69f96354c0f11`
and `4841ac8316874dccb4688295edf4c2952e7d637a64b7f47eedd86aa9d5250891`.
