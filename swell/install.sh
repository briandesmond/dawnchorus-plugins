#!/bin/bash
# Build Swell and install it for this Mac. The work is seabed's -- see
# ../seabed/tools/install -- because it is the same job for both products.
set -e
export PRODUCT=swell
export BUNDLE=Swell.clap
export ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec "$ROOT/../seabed/tools/install" "$@"
