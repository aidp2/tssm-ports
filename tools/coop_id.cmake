# The co-op version's fingerprint (docs/MULTIPLAYER.md 14.1), run at every
# build by CMakeLists.txt and by hand on any checkout:
#
#   cmake -DSRC=<repository> [-DOUT=<coop_id.h>] [-DGIT=<git>] -P tools/coop_id.cmake
#
# It hashes the git object IDs of what both games must agree on: the game
# code's trees and the co-op and protocol files. Not the commit, so the PC,
# Android and Switch branches give one ID when that code is the same; not the
# renderer (librw is patched at every PC configure), the socket backends, the
# GUI or the platform folders, which do not change what the two games agree
# on. A working-copy change to a covered file is mixed in by content, so a
# changed copy gets its own ID and two identical changes still match.
#
# Prints the ID and the version code the Co-op tab shows. With OUT, writes the
# header iCoop.cpp includes, only when its text changes.

cmake_minimum_required(VERSION 3.16)

if(NOT SRC)
  message(FATAL_ERROR "coop_id.cmake: pass -DSRC=<repository>")
endif()
if(NOT GIT)
  find_program(GIT git)
endif()

# Covered: these trees whole, and in src/SB/Core/pc the files matching
# kPcFiles but not kPcSkip. Local co-op's files are left out: they are the
# pipe between two copies of one program on one PC, never between devices.
# So is iCoopNull.cpp, a build without co-op (which has no partner).
set(kTrees src/SB/Game src/SB/Core/x src/SB/Core/gc include src/rwsdk src/dolphin)
set(kPcDir src/SB/Core/pc)
# One pattern per file family: CMake 3.22 (the Android NDK's) allows only 10 groups in a
# regular expression, which a single combined pattern exceeds.
set(kPcFiles
  "^src/SB/Core/pc/iCoop[A-Za-z0-9_]*\\.(cpp|h)$"
  "^src/SB/Core/pc/iCheats(Game)?\\.(cpp|h)$"
  "^src/SB/Core/pc/iGameplayShared\\.(cpp|h)$"
  "^src/SB/Core/pc/iPlayerOpts\\.(cpp|h)$"
  "^src/SB/Core/pc/iChallenge(Config|s)\\.(cpp|h)$"
  "^src/SB/Core/pc/iReplay(Rules)?\\.(cpp|h)$"
  "^src/SB/Core/pc/iNet(Proto|Session|Disc)\\.(cpp|h)$"
  "^src/SB/Core/pc/iNetWire\\.h$"
  "^src/SB/Core/pc/iNetGhost\\.cpp$"
  "^src/SB/Core/pc/iGhost(Net|Data|Settings|Files)?\\.(cpp|h)$"
  "^src/SB/Core/pc/iCutscene\\.cpp$")
set(kPcSkip "^src/SB/Core/pc/iCoop(Local|Null)")

function(coop_covered path out)
  set(hit FALSE)
  foreach(t ${kTrees})
    string(LENGTH "${t}/" n)
    string(SUBSTRING "${path}" 0 ${n} head)
    if(head STREQUAL "${t}/")
      set(hit TRUE)
    endif()
  endforeach()
  if(NOT path MATCHES "${kPcSkip}")
    foreach(re IN LISTS kPcFiles)
      if(path MATCHES "${re}")
        set(hit TRUE)
      endif()
    endforeach()
  endif()
  set(${out} ${hit} PARENT_SCOPE)
endfunction()

function(coop_git out ok)
  execute_process(COMMAND "${GIT}" -C "${SRC}" ${ARGN}
                  RESULT_VARIABLE r OUTPUT_VARIABLE o ERROR_QUIET)
  set(${out} "${o}" PARENT_SCOPE)
  if(r EQUAL 0)
    set(${ok} TRUE PARENT_SCOPE)
  else()
    set(${ok} FALSE PARENT_SCOPE)
  endif()
endfunction()

set(text "tssm-coop id/1\n")
set(good FALSE)
if(GIT)
  set(good TRUE)
  foreach(t ${kTrees})
    coop_git(id ok rev-parse --verify -q "HEAD:${t}")
    string(STRIP "${id}" id)
    if(NOT ok OR id STREQUAL "")
      set(good FALSE)
    endif()
    string(APPEND text "tree ${t} ${id}\n")
  endforeach()
  coop_git(listing ok ls-tree HEAD "${kPcDir}/")
  if(NOT ok)
    set(good FALSE)
  endif()
  string(REPLACE "\n" ";" lines "${listing}")
  set(blobs 0)
  foreach(l ${lines})
    # "<mode> blob <id>\t<path>"
    if(l MATCHES "^[0-7]+ blob ([0-9a-f]+)\t(.+)$")
      set(id "${CMAKE_MATCH_1}")
      set(p "${CMAKE_MATCH_2}")
      coop_covered("${p}" hit)
      if(hit)
        string(APPEND text "blob ${p} ${id}\n")
        math(EXPR blobs "${blobs} + 1")
      endif()
    endif()
  endforeach()
  if(blobs EQUAL 0)
    set(good FALSE)
  endif()

  # Working-copy changes: status refreshes the index's file times first, so
  # a file only touched is not counted.
  coop_git(status ok -c core.quotepath=off status --porcelain=v1 --untracked-files=all --no-renames
           -- ${kTrees} "${kPcDir}")
  if(NOT ok)
    set(good FALSE)
  endif()
  string(REPLACE "\n" ";" lines "${status}")
  set(changed)
  foreach(l ${lines})
    if(l MATCHES "^...(.+)$")
      set(p "${CMAKE_MATCH_1}")
      if(p MATCHES "^\"")
        set(good FALSE) # a name git had to quote: not one of ours
      endif()
      coop_covered("${p}" hit)
      if(hit)
        list(APPEND changed "${p}")
      endif()
    endif()
  endforeach()
  if(changed)
    list(SORT changed)
    list(REMOVE_DUPLICATES changed)
  endif()
  foreach(p ${changed})
    if(EXISTS "${SRC}/${p}" AND NOT IS_DIRECTORY "${SRC}/${p}")
      coop_git(id ok hash-object -- "${p}")
      string(STRIP "${id}" id)
      if(NOT ok)
        set(good FALSE)
      endif()
    else()
      set(id "deleted")
    endif()
    string(APPEND text "changed ${p} ${id}\n")
  endforeach()
endif()

if(good)
  string(SHA256 coop_id "${text}")
else()
  set(coop_id "unknown")
  message(WARNING "coop_id.cmake: no git checkout at ${SRC}: the co-op version is \"unknown\" and plays only "
                  "with other \"unknown\" builds")
endif()

# The version code: iNet::build_id's text, so this matches the Co-op tab.
file(STRINGS "${SRC}/${kPcDir}/iNetProto.h" proto REGEX "kProtoVersion = [0-9]+")
string(REGEX REPLACE ".*kProtoVersion = ([0-9]+).*" "\\1" proto "${proto}")
# The 0.9.9 desktop save-menu hotfix changes covered files, but only for
# local save labels, slot display, and fonts. The 0.9.10 hotfix changes only
# the local game files check (iCoopAssets.cpp, iCoop.cpp: no file written but
# its own cache, and it stops when the game quits); the files code it sends
# is the same. The 0.9.10 enemy cloud fix (issue 2) changes only how this
# game's own clouds move and how often a Fogger breathes, by the frame's time:
# the host's clouds decide every hit, the guest's are only drawn, and at 60
# nothing changes. Its setting (Enemy clouds: original, same_size, gamecube)
# is each game's own and is not sent: the host's choice decides the hits, a
# guest's only shapes its harmless copy, and original is 0.9.9's own clouds.
# Keep these exact fingerprints compatible with the published protocol 21
# builds on all platforms:
#   8f50ee15 the 0.9.9 desktop save-menu hotfix (Windows, Linux)
#   6b21eb18 that one plus the 0.9.10 files check fix (Windows, Linux)
#   7cb843bc the published 0.9.9 tree plus the 0.9.10 files check fix (macOS)
#   1d1c0dc3 6b21eb18 plus the cloud fix (Windows, Linux)
#   5e4120e7 7cb843bc plus the cloud fix (macOS, Android, Switch)
#   a3b695d2 1d1c0dc3 plus the enemy clouds setting (Windows, Linux)
#   a7f98fdb 5e4120e7 plus the enemy clouds setting (macOS)
if(proto STREQUAL "21" AND coop_id MATCHES
    "^(8f50ee15d86f8892738f0cf776d13ad16b39d85af3b9d024b01392495df53ceb|6b21eb188f12e6cb42b5b909d338402a28e7a03d57fbf4f6460ac1fb214b0270|7cb843bc78f49c5237103b7f3b9773ba761e4c9288c81f5783fe04ca21296ba9|1d1c0dc3818bddce71e66b0584024ef084c772fce4d301e477351aa46eab0dc9|5e4120e771e9611ced41610dac870c3bbe6f9007f10216c851fa671bd9a860bc|a3b695d22f6cff3d93d0f8030469e4e77b4181f68d15fff939f5967a8e5ed956|a7f98fdb076eeed0a42a15336c4dbd9e03163517a9ca458ad358f0685cba79a1)$")
  set(coop_id "084df4fe4aa3e08a7e79b5d1121c9eb8f2943098b237a9134631a658def7a588")
endif()
string(SHA256 full "tssm-coop build/2 ${coop_id} proto ${proto}")
string(SUBSTRING "${full}" 0 8 code)

list(LENGTH changed nchanged)
if(nchanged GREATER 0)
  message(STATUS "co-op version ${code} (protocol ${proto}, id ${coop_id}, ${nchanged} changed files)")
else()
  message(STATUS "co-op version ${code} (protocol ${proto}, id ${coop_id})")
endif()
if(VERBOSE)
  message(STATUS "co-op id text:\n${text}")
endif()

if(OUT)
  set(header "// Generated by tools/coop_id.cmake at build time. Do not edit.\n"
             "#define TSSM_COOP_ID \"${coop_id}\"\n"
             "#define TSSM_COOP_CODE \"${code}\"\n"
             "#define TSSM_COOP_PROTO ${proto}\n")
  string(CONCAT header ${header})
  set(old "")
  if(EXISTS "${OUT}")
    file(READ "${OUT}" old)
  endif()
  if(NOT old STREQUAL header)
    file(WRITE "${OUT}" "${header}")
  endif()
endif()
