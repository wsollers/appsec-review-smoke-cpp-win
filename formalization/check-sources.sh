#!/usr/bin/env bash
set -euo pipefail

# Run from the repository root. Review the mapping before revising a digest.
check() {
  printf '%s (%s): ' "$1" "$2"
  sed -n "$2" "$1" | sha256sum --check <(printf '%s  -\n' "$3")
}

check app/src/api.cpp '19,23p;49p;51,52p;60,63p;69,70p;100,103p' 8868cc554b3498d952dcb0151cc796fb5cf7cd7bfcea0ca8ebac40c0a074a413
check app/src/collection.cpp '24,25p;28p;55p;58,61p' aeb916630312b855ec9f11eaa4d63c91e9f89f087425f8b8276a47d3bb35cc98
check app/src/media.cpp '19,23p;27,30p;32p;55p' 5a1eb6bc31b810d561aef63e4ce9a062cff83a57e897ee5bdf94aecea382fe51
check app/src/game_services.cpp '16,30p;37,60p;89,93p;101p;110,111p;119p;121p;124p;126p;129p;131p;134p;136p;139p;141p;144p;146p;149p;152p;156p;159p;163p;166p;170p;173p;177p;180p;196p;214p;220p;224p;227p;229,230p;234,235p;238p;240p;243p;245p;248p;251p' 8ca9f042001851031a9b6541c4986a3f18de6a3e786f130cf29444b26df86a99
check app/src/economy.cpp '22,36p;188,192p' 4bb75373e978e1cb08d02a07adedea3a94ef4a29824839feaac9dc5020cea5ca
check app/src/matchmaking.cpp '24,38p;56,79p;108,112p;120p;335p;338p' 4e27925af7ee60081108195a5d5e4ad5e2a58691763bcbfb41cc799c54272fd9
check app/src/save_crash.cpp '19,33p;40,63p;140,152p;180,182p;193,197p;350p;423p;428p;449p' bb19e57fee01ee3fc557699cdef0fac0c33b3e0326c021741f0207ce2a65e93b
check gameserver/src/udp_protocol.hpp '47,59p' 85d24a4d5be1dfb0ff2ac1d2c9d0babe271830944b3d653a177f5cca37167f1d
check gameserver/src/udp_server.cpp '98,163p;165,181p;301,306p;318,320p;493p;495,520p;529,535p;540,543p;547,567p;651p' d853cd4866242dfe2ed5e822511271ed6375995484bac5738b2910f93006bcad
check src/store.cpp '13,25p;32,35p;38,64p;89,97p;108,110p;119,120p;147,179p' 6fc93d6bc971763b7a6b878adec21da1d9210ba967704092c2984ef46a92dd76
check src/store.h '15p;20,24p;26,28p;35,40p;44p;52,53p' 286c1e7c89d60054cb944bcfa2de812c6acd3b322547ca698bc4982c24395483
check src/main.cpp '16,17p' f0bcb96ae2a9408cd46f230de3cf6189c3f9b86d0158281e27eb80b8214d87b4
check src/worker.cpp '37p;40p' 7186fc49ee25d031b1561add5044498ed7cc66ae51c6a331e1472d046719f95a
check openapi.yaml '110,135p;154,156p;332,343p;670,679p;752,758p;898,928p' 0f347f4352c4397acd5493635da4f4296e08ab4f8dcce0b357b5945efc1b4400
check design.md '3,8p;93,96p;125,132p' be0d6d431c3b31461cde108c7184fbe26f7fc1f2fa87a8014fb83754099b6018
