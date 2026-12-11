# The add-ons' Build Date for reproducible builds (R-1848), run on every build by the root CMakeLists.txt's
# renodx_source_date_epoch target:
#   cmake -D GIT_EXECUTABLE=<git> -D RENODX_SOURCE_DIR=<tree> -D OUTPUT=<file> -P source-date-epoch.cmake
# Writes the build's SOURCE_DATE_EPOCH, else HEAD's commit time (empty without git or a repository: then __DATE__ is
# the compile time). The file is rewritten only when the value changes, so only a new commit recompiles the add-ons
# that depend on it.
if(DEFINED ENV{SOURCE_DATE_EPOCH})
  set(epoch "$ENV{SOURCE_DATE_EPOCH}")
elseif(GIT_EXECUTABLE)
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" log -1 --format=%ct
    WORKING_DIRECTORY "${RENODX_SOURCE_DIR}"
    OUTPUT_VARIABLE epoch
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
endif()
file(WRITE "${OUTPUT}.tmp" "${epoch}")
file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
