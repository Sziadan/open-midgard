# PK44-OTP-BOUNDARY

The selected login server's `LoginPacketDatabase` registers `0ACF` as a fixed 68-byte C2S `CT_AUTH` request, with no packet version guard. Its body is declared as 66 opaque bytes (`src/common/packets.hpp:651–655`, `src/login/loginclif.cpp:475–496`). The handler calls `logclif_otp_result`, which sends the fixed current server response as `0AE3` `TC_RESULT`. The 34-byte structure contains length, type, and two fixed-width text fields (`packets.hpp:657–664`, `loginclif.cpp:463–481`).

The source establishes a login-stage stub exchange. The handler does not derive a login result from the request body. The current client has no corresponding producer or receiver. Original client support and whether a deployed login server expects the exchange remain open. The selected gameplay registry does not describe this login path.
