#!/usr/bin/env bash
# Shared logging for the documented build scripts; source from Bash.

iso_run_logged() {
    {
        printf 'Command:'
        printf ' %q' "$@"
        printf '\n'
    } | tee -a "$ISO_BUILD_LOG"
    set +e
    "$@" 2>&1 | tee -a "$ISO_BUILD_LOG"
    local iso_command_status=${PIPESTATUS[0]}
    set -e
    printf 'Exit code: %s\n' "$iso_command_status" | tee -a "$ISO_BUILD_LOG"
    return "$iso_command_status"
}
