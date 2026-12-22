# Run by ctest as the test "app_starts" (see CMakeLists.txt): fails when the app cannot start from
# a copy outside the build tree.
#
# Why a copy: Qt also looks for QML modules next to the executable, and the build tree has the
# module's qmldir there. An app that only finds its QML that way works for every developer and
# fails for everyone who installs it.
#
# The app has no reason to exit by itself, so still running when the time is up is the success; a
# QML module that does not load makes it exit with 1 right away. ctest gives it the test home and
# the offscreen platform, so no window opens and nothing of the user's is read.

set(copy_dir "$ENV{HOME}/app-starts")
file(REMOVE_RECURSE "${copy_dir}")
file(COPY "${APP}" DESTINATION "${copy_dir}")
get_filename_component(app_name "${APP}" NAME)

execute_process(
    COMMAND "${copy_dir}/${app_name}"
    WORKING_DIRECTORY "${copy_dir}"
    TIMEOUT 3
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
)
file(REMOVE_RECURSE "${copy_dir}")

if(NOT result MATCHES "timeout")
    message(FATAL_ERROR "The app stopped by itself (${result}):\n${output}")
endif()
