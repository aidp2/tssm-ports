# check_source.cmake: stops a build whose source checkout is only partly
# updated, before anything compiles. CMakeLists.txt runs it on every build.
#
#   cmake -DSRC=<source dir> [-DGIT=<git>] -P check_source.cmake
#
# A "git pull" updates the port's own files but not the submodules in
# third_party/ (librw, SDL, ...), and an interrupted git command leaves
# .git/index.lock behind and the files half updated. Either one builds, links
# and then crashes far from the cause. Outside a git checkout (a downloaded
# zip), or without git, there is nothing to check.

if(NOT SRC)
  message(FATAL_ERROR "check_source.cmake: give -DSRC=<source dir>")
endif()
if(NOT GIT)
  set(GIT git)
endif()

# Only the port's own checkout: a source tree copied into some other
# repository is not checked against that repository.
# (An empty prefix: SRC is the top of its checkout, whatever form of path
# this git prints.)
execute_process(COMMAND "${GIT}" rev-parse --show-prefix
                WORKING_DIRECTORY "${SRC}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _prefix
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT _rc EQUAL 0 OR NOT _prefix STREQUAL "")
  return()
endif()

set(_how "Then build again; if it still fails, delete the build folder and build again \
(src/SB/Core/pc/README.md, \"Updating your build\"). To build anyway, configure with \r
-DTSSM_SOURCE_CHECK=OFF.")

execute_process(COMMAND "${GIT}" rev-parse --git-path index.lock
                WORKING_DIRECTORY "${SRC}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _lock
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(_rc EQUAL 0 AND NOT IS_ABSOLUTE "${_lock}")
  set(_lock "${SRC}/${_lock}")
endif()
# A lock less than a minute old is a git command at work (an editor, another
# build's tools/build_info.cmake), not one that was cut off.
set(_stale_lock FALSE)
if(_rc EQUAL 0 AND EXISTS "${_lock}")
  file(TIMESTAMP "${_lock}" _lock_time "%s" UTC)
  string(TIMESTAMP _now "%s" UTC)
  if(_lock_time)
    math(EXPR _lock_age "${_now} - ${_lock_time}")
    if(_lock_age GREATER 60)
      set(_stale_lock TRUE)
    endif()
  endif()
endif()
if(_stale_lock)
  message(FATAL_ERROR "\nThe source may be only partly updated: git left ${_lock} behind, \
which means a git command was interrupted or is still running.\n\
Close any other program using git on this folder, delete that file, and run the update \
again (git pull, then git submodule update --init --depth 1). ${_how}\n")
endif()

execute_process(COMMAND "${GIT}" ls-files --unmerged
                WORKING_DIRECTORY "${SRC}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _unmerged
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(_rc EQUAL 0 AND NOT _unmerged STREQUAL "")
  message(FATAL_ERROR "\nThe source has files git could not merge (git status lists them). \
Fix them, or start over with: git reset --hard origin/<branch>, which throws away your own \
changes. ${_how}\n")
endif()

# "+": the submodule is at another commit than this source wants.
# "-" (not fetched) is CMakeLists.txt's own check, for the ones a build needs.
execute_process(COMMAND "${GIT}" submodule status
                WORKING_DIRECTORY "${SRC}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _status
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(_rc EQUAL 0)
  string(REPLACE "\n" ";" _lines "${_status}")
  set(_stale "")
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "^[+U][0-9a-f]+ ([^ ]+)")
      list(APPEND _stale "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  if(_stale)
    string(REPLACE ";" ", " _stale "${_stale}")
    message(FATAL_ERROR "\nThe source was updated but not its submodules. Not at the \
version this source needs: ${_stale}.\n\
Run: git submodule update --init --depth 1\n${_how}\n")
  endif()
endif()
