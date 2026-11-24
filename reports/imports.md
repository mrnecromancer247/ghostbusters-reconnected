# XEX imports vs rexglue-sdk

- xam.xex ver 201f2a00 min 201ccb00: 159 imports
- xboxkrnl.exe ver 201f2a00 min 201ccb00: 165 imports

Classes: {'IMPL': 252, 'STUB': 48, 'IMPL+STUBLOG': 9, 'MISSING': 15}


## Network/online/session/user imports (90)

| lib | ord | name | rec | class | note |
|---|---|---|---|---|---|
| xam.xex | 0x001 | NetDll_WSAStartup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x002 | NetDll_WSACleanup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x003 | NetDll_socket | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x004 | NetDll_closesocket | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x005 | NetDll_shutdown | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x006 | NetDll_ioctlsocket | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x007 | NetDll_setsockopt | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x008 | NetDll_getsockopt | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x009 | NetDll_getsockname | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00A | NetDll_getpeername | thunk/var | STUB |  |
| xam.xex | 0x00B | NetDll_bind | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00C | NetDll_connect | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00D | NetDll_listen | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00E | NetDll_accept | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00F | NetDll_select | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x010 | NetDll_WSAGetOverlappedResult | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x011 | NetDll_WSACancelOverlappedIO | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x012 | NetDll_recv | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x013 | NetDll_WSARecv | thunk/var | STUB |  |
| xam.xex | 0x014 | NetDll_recvfrom | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x015 | NetDll_WSARecvFrom | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x016 | NetDll_send | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x017 | NetDll_WSASend | thunk/var | STUB |  |
| xam.xex | 0x018 | NetDll_sendto | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x019 | NetDll_WSASendTo | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01A | NetDll_inet_addr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01B | NetDll_WSAGetLastError | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01C | NetDll_WSASetLastError | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01D | NetDll_WSACreateEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01E | NetDll_WSACloseEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01F | NetDll_WSASetEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x020 | NetDll_WSAResetEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x021 | NetDll_WSAWaitForMultipleEvents | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x022 | NetDll___WSAFDIsSet | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x023 | NetDll_WSAEventSelect | thunk/var | STUB |  |
| xam.xex | 0x033 | NetDll_XNetStartup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x034 | NetDll_XNetCleanup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x035 | NetDll_XNetRandom | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x036 | NetDll_XNetCreateKey | thunk/var | STUB |  |
| xam.xex | 0x037 | NetDll_XNetRegisterKey | thunk/var | STUB |  |
| xam.xex | 0x038 | NetDll_XNetUnregisterKey | thunk/var | STUB |  |
| xam.xex | 0x039 | NetDll_XNetXnAddrToInAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x03A | NetDll_XNetServerToInAddr | thunk/var | STUB |  |
| xam.xex | 0x03B | NetDll_XNetTsAddrToInAddr | thunk/var | STUB |  |
| xam.xex | 0x03C | NetDll_XNetInAddrToXnAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x03D | NetDll_XNetInAddrToServer | thunk/var | STUB |  |
| xam.xex | 0x03E | NetDll_XNetInAddrToString | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x03F | NetDll_XNetUnregisterInAddr | thunk/var | STUB |  |
| xam.xex | 0x040 | NetDll_XNetXnAddrToMachineId | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x041 | NetDll_XNetConnect | thunk/var | STUB |  |
| xam.xex | 0x042 | NetDll_XNetGetConnectStatus | thunk/var | STUB |  |
| xam.xex | 0x043 | NetDll_XNetDnsLookup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x044 | NetDll_XNetDnsRelease | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x045 | NetDll_XNetQosListen | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x046 | NetDll_XNetQosLookup | thunk/var | STUB |  |
| xam.xex | 0x047 | NetDll_XNetQosServiceLookup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x048 | NetDll_XNetQosRelease | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x049 | NetDll_XNetGetTitleXnAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x04A | NetDll_XNetGetDebugXnAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x04B | NetDll_XNetGetEthernetLinkStatus | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x04C | NetDll_XNetGetBroadcastVersionStatus | thunk/var | STUB |  |
| xam.xex | 0x04D | NetDll_XNetQosGetListenStats | thunk/var | STUB |  |
| xam.xex | 0x04E | NetDll_XNetGetOpt | thunk/var | IMPL+STUBLOG | src/xam/xam_net.cpp |
| xam.xex | 0x04F | NetDll_XNetSetOpt | thunk/var | STUB |  |
| xam.xex | 0x051 | NetDll_XNetReplaceKey | thunk/var | STUB |  |
| xam.xex | 0x052 | NetDll_XNetGetXnAddrPlatform | thunk/var | STUB |  |
| xam.xex | 0x053 | NetDll_XNetGetSystemLinkPort | thunk/var | STUB |  |
| xam.xex | 0x054 | NetDll_XNetSetSystemLinkPort | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x135 | XNetLogonGetMachineID | thunk/var | STUB |  |
| xam.xex | 0x136 | XNetLogonGetTitleID | thunk/var | STUB |  |
| xam.xex | 0x1F4 | XMsgInProcessCall | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1F6 | XMsgSystemProcessCall | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1F7 | XMsgStartIORequest | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1F8 | XMsgCancelIORequest | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1FC | XMsgStartIORequestEx | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x20A | XamUserGetXUID | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x20E | XamUserGetName | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x210 | XamUserGetSigninState | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x212 | XamUserCheckPrivilege | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x213 | XamUserAreUsersFriends | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x217 | XamUserGetMembershipTierFromXUID | thunk/var | STUB |  |
| xam.xex | 0x218 | XamUserGetOnlineCountryFromXUID | thunk/var | STUB |  |
| xam.xex | 0x219 | XamUserReadProfileSettings | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x21A | XamUserWriteProfileSettings | thunk/var | IMPL+STUBLOG | src/xam/xam_user.cpp |
| xam.xex | 0x28B | XNotifyGetNext | thunk/var | IMPL | src/xam/xam_notify.cpp |
| xam.xex | 0x28C | XNotifyPositionUI | thunk/var | IMPL | src/xam/xam_notify.cpp |
| xam.xex | 0x2EE | XamUserCreateAchievementEnumerator | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x2F7 | XamUserCreateStatsEnumerator | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x316 | XamSessionCreateHandle | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x317 | XamSessionRefObjByHandle | thunk/var | IMPL | src/xam/xam_user.cpp |

## All non-IMPL imports (72)

| lib | ord | name | rec | class | note |
|---|---|---|---|---|---|
| xam.xex | 0x00A | NetDll_getpeername | thunk/var | STUB |  |
| xam.xex | 0x013 | NetDll_WSARecv | thunk/var | STUB |  |
| xam.xex | 0x017 | NetDll_WSASend | thunk/var | STUB |  |
| xam.xex | 0x023 | NetDll_WSAEventSelect | thunk/var | STUB |  |
| xam.xex | 0x036 | NetDll_XNetCreateKey | thunk/var | STUB |  |
| xam.xex | 0x037 | NetDll_XNetRegisterKey | thunk/var | STUB |  |
| xam.xex | 0x038 | NetDll_XNetUnregisterKey | thunk/var | STUB |  |
| xam.xex | 0x03A | NetDll_XNetServerToInAddr | thunk/var | STUB |  |
| xam.xex | 0x03B | NetDll_XNetTsAddrToInAddr | thunk/var | STUB |  |
| xam.xex | 0x03D | NetDll_XNetInAddrToServer | thunk/var | STUB |  |
| xam.xex | 0x03F | NetDll_XNetUnregisterInAddr | thunk/var | STUB |  |
| xam.xex | 0x041 | NetDll_XNetConnect | thunk/var | STUB |  |
| xam.xex | 0x042 | NetDll_XNetGetConnectStatus | thunk/var | STUB |  |
| xam.xex | 0x046 | NetDll_XNetQosLookup | thunk/var | STUB |  |
| xam.xex | 0x04C | NetDll_XNetGetBroadcastVersionStatus | thunk/var | STUB |  |
| xam.xex | 0x04D | NetDll_XNetQosGetListenStats | thunk/var | STUB |  |
| xam.xex | 0x04E | NetDll_XNetGetOpt | thunk/var | IMPL+STUBLOG | src/xam/xam_net.cpp |
| xam.xex | 0x04F | NetDll_XNetSetOpt | thunk/var | STUB |  |
| xam.xex | 0x051 | NetDll_XNetReplaceKey | thunk/var | STUB |  |
| xam.xex | 0x052 | NetDll_XNetGetXnAddrPlatform | thunk/var | STUB |  |
| xam.xex | 0x053 | NetDll_XNetGetSystemLinkPort | thunk/var | STUB |  |
| xam.xex | 0x135 | XNetLogonGetMachineID | thunk/var | STUB |  |
| xam.xex | 0x136 | XNetLogonGetTitleID | thunk/var | STUB |  |
| xam.xex | 0x217 | XamUserGetMembershipTierFromXUID | thunk/var | STUB |  |
| xam.xex | 0x218 | XamUserGetOnlineCountryFromXUID | thunk/var | STUB |  |
| xam.xex | 0x21A | XamUserWriteProfileSettings | thunk/var | IMPL+STUBLOG | src/xam/xam_user.cpp |
| xam.xex | 0x263 | XamContentLaunchImage | thunk/var | STUB |  |
| xam.xex | 0x268 | XamContentResolve | thunk/var | IMPL+STUBLOG | src/xam/xam_content.cpp |
| xam.xex | 0x26A | XamContentInstall | thunk/var | STUB |  |
| xam.xex | 0x2BE | XamShowSigninUIp | thunk/var | STUB |  |
| xam.xex | 0x2BF | XamShowFriendsUI | thunk/var | STUB |  |
| xam.xex | 0x2C0 | XamShowMessagesUI | thunk/var | STUB |  |
| xam.xex | 0x2C2 | XamShowQuickChatUI | thunk/var | STUB |  |
| xam.xex | 0x2C3 | XamShowVoiceMailUI | thunk/var | STUB |  |
| xam.xex | 0x2C5 | XamShowAchievementsUI | thunk/var | STUB |  |
| xam.xex | 0x2C6 | XamShowPlayerReviewUI | thunk/var | STUB |  |
| xam.xex | 0x2C7 | XamShowMarketplaceUI | thunk/var | STUB |  |
| xam.xex | 0x2C8 | XamShowPlayersUI | thunk/var | STUB |  |
| xam.xex | 0x2CC | XamShowMessageComposeUI | thunk/var | STUB |  |
| xam.xex | 0x2CD | XamShowGameInviteUI | thunk/var | STUB |  |
| xam.xex | 0x2CE | XamShowFriendRequestUI | thunk/var | STUB |  |
| xam.xex | 0x2D5 | XamShowGamerCardUIForXUID | thunk/var | STUB |  |
| xam.xex | 0x2D9 | XamShowDirtyDiscErrorUI | thunk/var | IMPL+STUBLOG | src/xam/xam_ui.cpp |
| xam.xex | 0x2E5 | XamShowCustomMessageComposeUI | thunk/var | STUB |  |
| xam.xex | 0x2E6 | XamShowCustomPlayerListUI | thunk/var | STUB |  |
| xam.xex | 0x2E7 | XamShowMarketplaceDownloadItemsUI | thunk/var | STUB |  |
| xam.xex | 0x30E | XamVoiceSubmitPacket | thunk/var | STUB |  |
| xam.xex | 0x6A5 | XamShowGoldUpgradeUI | thunk/var | STUB |  |
| xboxkrnl.exe | 0x00E | ExEventObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x017 | ExSemaphoreObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x01B | ExThreadObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x01C | ExTimerObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x059 | KeDebugMonitorData | var | MISSING |  |
| xboxkrnl.exe | 0x0AD | KeTimeStampBundle | var | MISSING |  |
| xboxkrnl.exe | 0x0C0 | MmLockAndMapSegmentArray | thunk/var | STUB |  |
| xboxkrnl.exe | 0x0C9 | MmUnlockAndUnmapSegmentArray | thunk/var | STUB |  |
| xboxkrnl.exe | 0x0E8 | NtQueryInformationFile | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_io_info.cpp |
| xboxkrnl.exe | 0x0EF | NtQueryVolumeInformationFile | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_io_info.cpp |
| xboxkrnl.exe | 0x119 | RtlCaptureContext | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x147 | RtlUnwind | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x156 | XboxHardwareInfo | var | MISSING |  |
| xboxkrnl.exe | 0x158 | XboxKrnlVersion | var | MISSING |  |
| xboxkrnl.exe | 0x193 | XexExecutableModuleHandle | var | MISSING |  |
| xboxkrnl.exe | 0x1A5 | __C_specific_handler | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x1AE | ExLoadedCommandLine | var | MISSING |  |
| xboxkrnl.exe | 0x1BE | VdGlobalDevice | var | MISSING |  |
| xboxkrnl.exe | 0x1BF | VdGlobalXamDevice | var | MISSING |  |
| xboxkrnl.exe | 0x1C0 | VdGpuClockInMHz | var | MISSING |  |
| xboxkrnl.exe | 0x1C1 | VdHSIOCalibrationLock | var | MISSING |  |
| xboxkrnl.exe | 0x1C8 | VdQuerySystemCommandBuffer | thunk/var | STUB |  |
| xboxkrnl.exe | 0x1D8 | VdSetSystemCommandBuffer | thunk/var | STUB |  |
| xboxkrnl.exe | 0x266 | KeCertMonitorData | var | MISSING |  |

## All imports (324)

| lib | ord | name | rec | class | note |
|---|---|---|---|---|---|
| xam.xex | 0x001 | NetDll_WSAStartup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x002 | NetDll_WSACleanup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x003 | NetDll_socket | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x004 | NetDll_closesocket | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x005 | NetDll_shutdown | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x006 | NetDll_ioctlsocket | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x007 | NetDll_setsockopt | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x008 | NetDll_getsockopt | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x009 | NetDll_getsockname | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00A | NetDll_getpeername | thunk/var | STUB |  |
| xam.xex | 0x00B | NetDll_bind | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00C | NetDll_connect | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00D | NetDll_listen | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00E | NetDll_accept | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x00F | NetDll_select | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x010 | NetDll_WSAGetOverlappedResult | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x011 | NetDll_WSACancelOverlappedIO | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x012 | NetDll_recv | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x013 | NetDll_WSARecv | thunk/var | STUB |  |
| xam.xex | 0x014 | NetDll_recvfrom | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x015 | NetDll_WSARecvFrom | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x016 | NetDll_send | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x017 | NetDll_WSASend | thunk/var | STUB |  |
| xam.xex | 0x018 | NetDll_sendto | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x019 | NetDll_WSASendTo | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01A | NetDll_inet_addr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01B | NetDll_WSAGetLastError | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01C | NetDll_WSASetLastError | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01D | NetDll_WSACreateEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01E | NetDll_WSACloseEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x01F | NetDll_WSASetEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x020 | NetDll_WSAResetEvent | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x021 | NetDll_WSAWaitForMultipleEvents | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x022 | NetDll___WSAFDIsSet | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x023 | NetDll_WSAEventSelect | thunk/var | STUB |  |
| xam.xex | 0x033 | NetDll_XNetStartup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x034 | NetDll_XNetCleanup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x035 | NetDll_XNetRandom | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x036 | NetDll_XNetCreateKey | thunk/var | STUB |  |
| xam.xex | 0x037 | NetDll_XNetRegisterKey | thunk/var | STUB |  |
| xam.xex | 0x038 | NetDll_XNetUnregisterKey | thunk/var | STUB |  |
| xam.xex | 0x039 | NetDll_XNetXnAddrToInAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x03A | NetDll_XNetServerToInAddr | thunk/var | STUB |  |
| xam.xex | 0x03B | NetDll_XNetTsAddrToInAddr | thunk/var | STUB |  |
| xam.xex | 0x03C | NetDll_XNetInAddrToXnAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x03D | NetDll_XNetInAddrToServer | thunk/var | STUB |  |
| xam.xex | 0x03E | NetDll_XNetInAddrToString | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x03F | NetDll_XNetUnregisterInAddr | thunk/var | STUB |  |
| xam.xex | 0x040 | NetDll_XNetXnAddrToMachineId | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x041 | NetDll_XNetConnect | thunk/var | STUB |  |
| xam.xex | 0x042 | NetDll_XNetGetConnectStatus | thunk/var | STUB |  |
| xam.xex | 0x043 | NetDll_XNetDnsLookup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x044 | NetDll_XNetDnsRelease | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x045 | NetDll_XNetQosListen | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x046 | NetDll_XNetQosLookup | thunk/var | STUB |  |
| xam.xex | 0x047 | NetDll_XNetQosServiceLookup | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x048 | NetDll_XNetQosRelease | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x049 | NetDll_XNetGetTitleXnAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x04A | NetDll_XNetGetDebugXnAddr | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x04B | NetDll_XNetGetEthernetLinkStatus | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x04C | NetDll_XNetGetBroadcastVersionStatus | thunk/var | STUB |  |
| xam.xex | 0x04D | NetDll_XNetQosGetListenStats | thunk/var | STUB |  |
| xam.xex | 0x04E | NetDll_XNetGetOpt | thunk/var | IMPL+STUBLOG | src/xam/xam_net.cpp |
| xam.xex | 0x04F | NetDll_XNetSetOpt | thunk/var | STUB |  |
| xam.xex | 0x051 | NetDll_XNetReplaceKey | thunk/var | STUB |  |
| xam.xex | 0x052 | NetDll_XNetGetXnAddrPlatform | thunk/var | STUB |  |
| xam.xex | 0x053 | NetDll_XNetGetSystemLinkPort | thunk/var | STUB |  |
| xam.xex | 0x054 | NetDll_XNetSetSystemLinkPort | thunk/var | IMPL | src/xam/xam_net.cpp |
| xam.xex | 0x135 | XNetLogonGetMachineID | thunk/var | STUB |  |
| xam.xex | 0x136 | XNetLogonGetTitleID | thunk/var | STUB |  |
| xam.xex | 0x190 | XamInputGetCapabilities | thunk/var | IMPL | src/xam/xam_input.cpp |
| xam.xex | 0x191 | XamInputGetState | thunk/var | IMPL | src/xam/xam_input.cpp |
| xam.xex | 0x192 | XamInputSetState | thunk/var | IMPL | src/xam/xam_input.cpp |
| xam.xex | 0x198 | XamInputGetKeystrokeEx | thunk/var | IMPL | src/xam/xam_input.cpp |
| xam.xex | 0x1A0 | XamEnableInactivityProcessing | thunk/var | IMPL | src/xam/xam_input.cpp |
| xam.xex | 0x1A1 | XamResetInactivity | thunk/var | IMPL | src/xam/xam_input.cpp |
| xam.xex | 0x1A4 | XamLoaderLaunchTitle | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1A6 | XamLoaderSetLaunchData | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1A8 | XamLoaderGetLaunchData | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1A9 | XamLoaderTerminateTitle | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1CF | XamGetCurrentTitleId | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1EA | XamAlloc | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1EC | XamFree | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x1F4 | XMsgInProcessCall | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1F6 | XMsgSystemProcessCall | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1F7 | XMsgStartIORequest | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1F8 | XMsgCancelIORequest | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x1FC | XMsgStartIORequestEx | thunk/var | IMPL | src/xam/xam_msg.cpp |
| xam.xex | 0x20A | XamUserGetXUID | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x20E | XamUserGetName | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x210 | XamUserGetSigninState | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x212 | XamUserCheckPrivilege | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x213 | XamUserAreUsersFriends | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x217 | XamUserGetMembershipTierFromXUID | thunk/var | STUB |  |
| xam.xex | 0x218 | XamUserGetOnlineCountryFromXUID | thunk/var | STUB |  |
| xam.xex | 0x219 | XamUserReadProfileSettings | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x21A | XamUserWriteProfileSettings | thunk/var | IMPL+STUBLOG | src/xam/xam_user.cpp |
| xam.xex | 0x24E | XamCreateEnumeratorHandle | thunk/var | IMPL | src/xam/xam_enum.cpp |
| xam.xex | 0x24F | XamGetPrivateEnumStructureFromHandle | thunk/var | IMPL | src/xam/xam_enum.cpp |
| xam.xex | 0x250 | XamEnumerate | thunk/var | IMPL | src/xam/xam_enum.cpp |
| xam.xex | 0x259 | XamContentCreateEx | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x25A | XamContentClose | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x25B | XamContentDelete | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x25C | XamContentCreateEnumerator | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x25D | XamContentCreateDeviceEnumerator | thunk/var | IMPL | src/xam/xam_content_device.cpp |
| xam.xex | 0x25E | XamContentGetDeviceData | thunk/var | IMPL | src/xam/xam_content_device.cpp |
| xam.xex | 0x25F | XamContentGetDeviceName | thunk/var | IMPL | src/xam/xam_content_device.cpp |
| xam.xex | 0x260 | XamContentSetThumbnail | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x261 | XamContentGetThumbnail | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x262 | XamContentGetCreator | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x263 | XamContentLaunchImage | thunk/var | STUB |  |
| xam.xex | 0x265 | XamContentGetDeviceState | thunk/var | IMPL | src/xam/xam_content_device.cpp |
| xam.xex | 0x266 | XamContentGetLicenseMask | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x267 | XamContentFlush | thunk/var | IMPL | src/xam/xam_content.cpp |
| xam.xex | 0x268 | XamContentResolve | thunk/var | IMPL+STUBLOG | src/xam/xam_content.cpp |
| xam.xex | 0x26A | XamContentInstall | thunk/var | STUB |  |
| xam.xex | 0x280 | XamGetExecutionId | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x282 | XamGetSystemVersion | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x28A | XamNotifyCreateListener | thunk/var | IMPL | src/xam/xam_notify.cpp |
| xam.xex | 0x28B | XNotifyGetNext | thunk/var | IMPL | src/xam/xam_notify.cpp |
| xam.xex | 0x28C | XNotifyPositionUI | thunk/var | IMPL | src/xam/xam_notify.cpp |
| xam.xex | 0x2BC | XamShowSigninUI | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x2BE | XamShowSigninUIp | thunk/var | STUB |  |
| xam.xex | 0x2BF | XamShowFriendsUI | thunk/var | STUB |  |
| xam.xex | 0x2C0 | XamShowMessagesUI | thunk/var | STUB |  |
| xam.xex | 0x2C1 | XamShowKeyboardUI | thunk/var | IMPL | src/xam/xam_ui.cpp |
| xam.xex | 0x2C2 | XamShowQuickChatUI | thunk/var | STUB |  |
| xam.xex | 0x2C3 | XamShowVoiceMailUI | thunk/var | STUB |  |
| xam.xex | 0x2C5 | XamShowAchievementsUI | thunk/var | STUB |  |
| xam.xex | 0x2C6 | XamShowPlayerReviewUI | thunk/var | STUB |  |
| xam.xex | 0x2C7 | XamShowMarketplaceUI | thunk/var | STUB |  |
| xam.xex | 0x2C8 | XamShowPlayersUI | thunk/var | STUB |  |
| xam.xex | 0x2CA | XamShowMessageBoxUI | thunk/var | IMPL | src/xam/xam_ui.cpp |
| xam.xex | 0x2CB | XamShowDeviceSelectorUI | thunk/var | IMPL | src/xam/xam_ui.cpp |
| xam.xex | 0x2CC | XamShowMessageComposeUI | thunk/var | STUB |  |
| xam.xex | 0x2CD | XamShowGameInviteUI | thunk/var | STUB |  |
| xam.xex | 0x2CE | XamShowFriendRequestUI | thunk/var | STUB |  |
| xam.xex | 0x2D5 | XamShowGamerCardUIForXUID | thunk/var | STUB |  |
| xam.xex | 0x2D9 | XamShowDirtyDiscErrorUI | thunk/var | IMPL+STUBLOG | src/xam/xam_ui.cpp |
| xam.xex | 0x2DC | XamShowMessageBoxUIEx | thunk/var | IMPL | src/xam/xam_ui.cpp |
| xam.xex | 0x2E5 | XamShowCustomMessageComposeUI | thunk/var | STUB |  |
| xam.xex | 0x2E6 | XamShowCustomPlayerListUI | thunk/var | STUB |  |
| xam.xex | 0x2E7 | XamShowMarketplaceDownloadItemsUI | thunk/var | STUB |  |
| xam.xex | 0x2EE | XamUserCreateAchievementEnumerator | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x2F0 | XamWriteGamerTile | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x2F5 | XamReadTileToTexture | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x2F7 | XamUserCreateStatsEnumerator | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x30A | XamParseGamerTileKey | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x30C | XamVoiceCreate | thunk/var | IMPL | src/xam/xam_voice.cpp |
| xam.xex | 0x30D | XamVoiceHeadsetPresent | thunk/var | IMPL | src/xam/xam_voice.cpp |
| xam.xex | 0x30E | XamVoiceSubmitPacket | thunk/var | STUB |  |
| xam.xex | 0x30F | XamVoiceClose | thunk/var | IMPL | src/xam/xam_voice.cpp |
| xam.xex | 0x316 | XamSessionCreateHandle | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x317 | XamSessionRefObjByHandle | thunk/var | IMPL | src/xam/xam_user.cpp |
| xam.xex | 0x3CB | XGetAVPack | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x3CC | XGetGameRegion | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x3CD | XGetLanguage | thunk/var | IMPL | src/xam/xam_info.cpp |
| xam.xex | 0x3D1 | XGetVideoMode | thunk/var | IMPL | src/xam/xam_video.cpp |
| xam.xex | 0x6A5 | XamShowGoldUpgradeUI | thunk/var | STUB |  |
| xboxkrnl.exe | 0x001 | DbgBreakPoint | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_debug.cpp |
| xboxkrnl.exe | 0x003 | DbgPrint | thunk/var | IMPL |  |
| xboxkrnl.exe | 0x009 | ExAllocatePool | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x00D | ExCreateThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x00E | ExEventObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x00F | ExFreePool | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x010 | ExGetXConfigSetting | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xconfig.cpp |
| xboxkrnl.exe | 0x015 | ExRegisterTitleTerminateNotification | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x017 | ExSemaphoreObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x019 | ExTerminateThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x01B | ExThreadObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x01C | ExTimerObjectType | var | MISSING |  |
| xboxkrnl.exe | 0x020 | FscGetCacheElementCount | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x021 | FscSetCacheElementCount | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x028 | HalReturnToFirmware | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_hal.cpp |
| xboxkrnl.exe | 0x04D | KeAcquireSpinLockAtRaisedIrql | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x052 | KeBugCheck | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_debug.cpp |
| xboxkrnl.exe | 0x053 | KeBugCheckEx | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_debug.cpp |
| xboxkrnl.exe | 0x059 | KeDebugMonitorData | var | MISSING |  |
| xboxkrnl.exe | 0x05A | KeDelayExecutionThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x05D | KeEnableFpuExceptions | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x05F | KeEnterCriticalRegion | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x066 | KeGetCurrentProcessType | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x06B | KeLockL2 | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x06C | KeUnlockL2 | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x07D | KeLeaveCriticalRegion | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x081 | KeQueryBasePriorityThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x083 | KeQueryPerformanceFrequency | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x084 | KeQuerySystemTime | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x089 | KeReleaseSpinLockFromRaisedIrql | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x08F | KeResetEvent | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x097 | KeSetAffinityThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x099 | KeSetBasePriorityThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x09C | KeSetDisableBoostThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x09D | KeSetEvent | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0AD | KeTimeStampBundle | var | MISSING |  |
| xboxkrnl.exe | 0x0AF | KeWaitForMultipleObjects | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0B0 | KeWaitForSingleObject | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0B1 | KfAcquireSpinLock | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0B4 | KfReleaseSpinLock | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0BA | MmAllocatePhysicalMemoryEx | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0BD | MmFreePhysicalMemory | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0BE | MmGetPhysicalAddress | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0C0 | MmLockAndMapSegmentArray | thunk/var | STUB |  |
| xboxkrnl.exe | 0x0C2 | MmMapIoSpace | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0C4 | MmQueryAddressProtect | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0C5 | MmQueryAllocationSize | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0C6 | MmQueryStatistics | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0C7 | MmSetAddressProtect | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0C9 | MmUnlockAndUnmapSegmentArray | thunk/var | STUB |  |
| xboxkrnl.exe | 0x0CC | NtAllocateVirtualMemory | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0CD | NtCancelTimer | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0CE | NtClearEvent | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0CF | NtClose | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x0D1 | NtCreateEvent | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0D2 | NtCreateFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0D5 | NtCreateSemaphore | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0D7 | NtCreateTimer | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0DA | NtDuplicateObject | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x0DB | NtFlushBuffersFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0DC | NtFreeVirtualMemory | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0DF | NtOpenFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0E1 | NtProtectVirtualMemory | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0E2 | NtPulseEvent | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0E3 | NtQueueApcThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0E4 | NtQueryDirectoryFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0E7 | NtQueryFullAttributesFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0E8 | NtQueryInformationFile | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_io_info.cpp |
| xboxkrnl.exe | 0x0EE | NtQueryVirtualMemory | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_memory.cpp |
| xboxkrnl.exe | 0x0EF | NtQueryVolumeInformationFile | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_io_info.cpp |
| xboxkrnl.exe | 0x0F0 | NtReadFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0F1 | NtReadFileScatter | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x0F3 | NtReleaseSemaphore | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0F5 | NtResumeThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0F6 | NtSetEvent | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0F7 | NtSetInformationFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io_info.cpp |
| xboxkrnl.exe | 0x0FA | NtSetTimerEx | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0FB | NtSignalAndWaitForSingleObjectEx | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0FC | NtSuspendThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0FD | NtWaitForSingleObjectEx | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0FE | NtWaitForMultipleObjectsEx | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x0FF | NtWriteFile | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_io.cpp |
| xboxkrnl.exe | 0x101 | NtYieldExecution | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x103 | ObCreateSymbolicLink | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x104 | ObDeleteSymbolicLink | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x105 | ObDereferenceObject | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x10B | ObLookupThreadByThreadId | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x10D | ObOpenObjectByName | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x10E | ObOpenObjectByPointer | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x110 | ObReferenceObjectByHandle | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_ob.cpp |
| xboxkrnl.exe | 0x119 | RtlCaptureContext | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x11A | RtlCompareMemory | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x11B | RtlCompareMemoryUlong | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x125 | RtlEnterCriticalSection | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x126 | RtlFillMemoryUlong | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x127 | RtlFreeAnsiString | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x12B | RtlImageXexHeaderField | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x12C | RtlInitAnsiString | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x12D | RtlInitUnicodeString | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x12E | RtlInitializeCriticalSection | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x12F | RtlInitializeCriticalSectionAndSpinCount | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x130 | RtlLeaveCriticalSection | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x133 | RtlMultiByteToUnicodeN | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x135 | RtlNtStatusToDosError | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_error.cpp |
| xboxkrnl.exe | 0x136 | RtlRaiseException | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_debug.cpp |
| xboxkrnl.exe | 0x13B | sprintf | thunk/var | IMPL |  |
| xboxkrnl.exe | 0x13F | RtlTimeFieldsToTime | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x140 | RtlTimeToTimeFields | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x141 | RtlTryEnterCriticalSection | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x142 | RtlUnicodeStringToAnsiString | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x143 | RtlUnicodeToMultiByteN | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x147 | RtlUnwind | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x14D | _vsnprintf | thunk/var | IMPL |  |
| xboxkrnl.exe | 0x14E | vsprintf | thunk/var | IMPL |  |
| xboxkrnl.exe | 0x152 | KeTlsAlloc | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x153 | KeTlsFree | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x154 | KeTlsGetValue | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x155 | KeTlsSetValue | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x156 | XboxHardwareInfo | var | MISSING |  |
| xboxkrnl.exe | 0x158 | XboxKrnlVersion | var | MISSING |  |
| xboxkrnl.exe | 0x193 | XexExecutableModuleHandle | var | MISSING |  |
| xboxkrnl.exe | 0x194 | XexCheckExecutablePrivilege | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x195 | XexGetModuleHandle | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x196 | XexGetModuleSection | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x197 | XexGetProcedureAddress | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x199 | XexLoadImage | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x1A1 | XexUnloadImage | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x1A2 | XexUnloadImageAndExitThread | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_xex.cpp |
| xboxkrnl.exe | 0x1A5 | __C_specific_handler | thunk/var | IMPL+STUBLOG | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp |
| xboxkrnl.exe | 0x1AE | ExLoadedCommandLine | var | MISSING |  |
| xboxkrnl.exe | 0x1B1 | VdCallGraphicsNotificationRoutines | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1B4 | VdEnableDisableClockGating | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1B6 | VdEnableRingBufferRPtrWriteBack | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1B9 | VdGetCurrentDisplayGamma | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1BA | VdGetCurrentDisplayInformation | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1BD | VdGetSystemCommandBuffer | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1BE | VdGlobalDevice | var | MISSING |  |
| xboxkrnl.exe | 0x1BF | VdGlobalXamDevice | var | MISSING |  |
| xboxkrnl.exe | 0x1C0 | VdGpuClockInMHz | var | MISSING |  |
| xboxkrnl.exe | 0x1C1 | VdHSIOCalibrationLock | var | MISSING |  |
| xboxkrnl.exe | 0x1C2 | VdInitializeEngines | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1C3 | VdInitializeRingBuffer | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1C5 | VdInitializeScalerCommandBuffer | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1C6 | VdIsHSIOTrainingSucceeded | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1C7 | VdPersistDisplay | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1C8 | VdQuerySystemCommandBuffer | thunk/var | STUB |  |
| xboxkrnl.exe | 0x1C9 | VdQueryVideoFlags | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1CA | VdQueryVideoMode | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1D3 | VdSetDisplayMode | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1D5 | VdSetGraphicsInterruptCallback | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1D8 | VdSetSystemCommandBuffer | thunk/var | STUB |  |
| xboxkrnl.exe | 0x1D9 | VdSetSystemCommandBufferGpuIdentifierAddress | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1DC | VdShutdownEngines | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x1DF | KiApcNormalRoutineNop | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_threading.cpp |
| xboxkrnl.exe | 0x1F3 | XAudioRegisterRenderDriverClient | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio.cpp |
| xboxkrnl.exe | 0x1F4 | XAudioUnregisterRenderDriverClient | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio.cpp |
| xboxkrnl.exe | 0x1F5 | XAudioSubmitRenderDriverFrame | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio.cpp |
| xboxkrnl.exe | 0x1F8 | XAudioGetVoiceCategoryVolume | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio.cpp |
| xboxkrnl.exe | 0x1FF | XAudioGetSpeakerConfig | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio.cpp |
| xboxkrnl.exe | 0x224 | XMACreateContext | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio_xma.cpp |
| xboxkrnl.exe | 0x226 | XMAReleaseContext | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_audio_xma.cpp |
| xboxkrnl.exe | 0x25B | VdSwap | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x266 | KeCertMonitorData | var | MISSING |  |
| xboxkrnl.exe | 0x269 | VdRetrainEDRAM | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
| xboxkrnl.exe | 0x26A | VdRetrainEDRAMWorker | thunk/var | IMPL | src/kernel/xboxkrnl/xboxkrnl_video.cpp |
