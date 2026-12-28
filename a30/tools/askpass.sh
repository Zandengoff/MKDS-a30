#!/bin/sh
# Optional SSH_ASKPASS helper for deploy.sh.
# Export A30_PASSWORD in your shell before running deploy.sh.
printf '%s\n' "${A30_PASSWORD:?set A30_PASSWORD for the A30 device}"
