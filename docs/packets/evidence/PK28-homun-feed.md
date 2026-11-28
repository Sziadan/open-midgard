# Homunculus feeding result

The selected five-byte `022F` frame routes to `Zc_Feed_Pet` at `0x5A61C0`. A nonzero result byte at offset 2 sets session state 29. A zero result reads the 16-bit food ID at offset 3, formats message 591 with the item name, and sends the two selected notice routes with COLORREF `0x1E1EF5`. When the current homunculus actor exists, the handler sends actor message 21 with emotion 4.

The selected binary pushes `0x24F` at `0x5A63D1` and the notice color at `0x5A63FD` and `0x5A6414`. The replay checks the frame length, a nonzero success result, both notice routes and color, the actor message, and failure without an actor. All 164 application checks and 473 standalone checks passed.

The feed result's next consumer is the owned homunculus actor. `Ref/dhxj/MercenaryAI.cpp::Proc` waits for an attack or skill motion to finish, starts action 56 with loop motion, and clears the feed state after a three-second interval. The native C++ controller currently leaves state 29 latched. Implement and replay that actor presentation separately from status-window updates and the server's hunger and intimacy deltas.

[Companion status evidence](PK28-companion-status.md).
