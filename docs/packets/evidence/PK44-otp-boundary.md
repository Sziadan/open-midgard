# PK44-OTP-BOUNDARY

## Selected server probe

On 2026-11-28, a MinGW probe compiled the pinned `CT_AUTH` and `TC_RESULT` declarations with `logclif_parse_otp_login` and `logclif_otp_result`. For two different 66-byte bodies, the handler returned the same 34 bytes, `e30a2200000000005331303030000000000000000000000000000000746f6b656e00`. The probe observed no authentication state change. The separate character PIN route is inactive in the selected 20080910 build. Neither the current account login profiles nor the checked-in reference provide a verified producer or consumer for this exchange.

The selected login server's `LoginPacketDatabase` registers `0ACF` as a fixed 68-byte C2S `CT_AUTH` request, with no packet version guard. Its body is declared as 66 opaque bytes (`src/common/packets.hpp:651–655`, `src/login/loginclif.cpp:475–496`). The handler calls `logclif_otp_result`, which sends the fixed current server response as `0AE3` `TC_RESULT`. The 34-byte structure contains length, type, and two fixed-width text fields (`packets.hpp:657–664`, `loginclif.cpp:463–481`).

The source establishes a login-stage stub exchange. The handler does not derive a login result from the request body. The current client has no corresponding producer or receiver. Original client support and whether a deployed login server expects the exchange remain open. The selected gameplay registry does not describe this login path.

## Running selected login service

The isolated `20080910` login executable with SHA-256 `90e4e639c74f7b8a2ca32cfca0d3d1fa1665d4e517cec54cf2575745793f80f3` returned the same 34-byte `0AE3` after two 68-byte `0ACF` requests on one connection. The request bodies were 66 zero bytes and the sequence 0 through 65. The test verified the full response bytes and an unchanged account login count in the disposable database. An ordinary `0064` sign-in on that same connection then received the 79-byte `0069` for the fixture account and incremented the login count once. Run the local fixture with `probe.py --otp-stub`.

## Production client boundary

The `login_unsolicited_otp_result` loopback case sends the captured `0AE3` frame during account login through `CRagConnection::RecvPacket` and `CLoginMode::OnUpdate`. The production unknown-opcode path closes the connection, clears the current login handshake, and preserves the account ID and mode-manager operation generation. The native error diagnosis survives reopening sign-in. The deployment-disabled MinGW `packet_stream_replay_checks` build and CTest passed in 18.43 seconds with the Qt and MinGW runtime directories on `PATH`. Replay executable SHA-256 was `9FC8512C2B267793CA91A2887A0D50ECCCBB852D94780704A8E05C6388A6C3D5`. This checks the unsupported-input boundary and leaves the 0ACF producer and 0AE3 result meaning open.
## Remaining acceptance

Keep `0ACF` and `0AE3` open until a supported login profile supplies a credential issuer and authoritative success and refusal behavior. Capture the request and result schema from that profile first. Then verify that the production login flow sends the credential only for that profile, advances only after an authoritative success, and returns safely to sign-in on refusal or an unsolicited result. The selected `20080910` service's fixed reply is evidence for the stub and the unsolicited-result regression check.

## Clean selected login control

The rebuilt `20080910` login executable repeated the two constant `0AE3` replies. SQL showed that the subsequent `0064` password sign-in was the only request to advance the login count. The supported credential exchange remains open. [Selected service identity and control](PK49.01-isolated-server-patch-set.json)

## Packaged Windows sign-in recovery

The deployment-disabled Windows package from `8b744073` (SHA-256 `fb9095c6322f115c13ab75deadff75706be7c9f46fcfc1ea7f1e4e597c91fb4d`) ran with sound effects muted. The loopback login relay accepted the first ordinary `0825` request and returned the captured stub `0AE3`. The client closed that socket. The native dialog read “Login error: server sent an unknown packet; connection closed.”

After dismissing the dialog, the tester submitted the same ordinary sign-in again. The relay passed the second `0825` to the isolated selected login service, which returned `0069`. The client accepted the account once, selected the character, entered Prontera and exited normally. The retry used the existing configured account login path. The original OTP credential issuer and supported OTP outcomes remain open.

The local run in `build-pk49-current/selected-login-unknown-retry-confirmed` recorded the relay events and native dialog text without storing the login request bodies. The relay log SHA-256 is `3ac0ffa79378e342558822a034f8fd696ff502cb197233691512ff61c11ff5a1`. The client log SHA-256 is `d02a340f5990cccbae6404cb9ba7a77380384cf73b9e9db06f35284ca77394aa`. [Packaged executable identity](PK49.04-independent-windows-build.md#shared-pickup-candidate)
