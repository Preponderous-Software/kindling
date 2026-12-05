// SHA-256 (FIPS 180-4), for checking a save's bytes before any of them are
// trusted. It is Strata's (modules/blobsave), which the save container uses.
#pragma once

#include "strata/blobsave/sha256.hpp"

namespace kindling {

using strata::blobsave::Sha256;
using strata::blobsave::sha256;
using strata::blobsave::toHex;

}  // namespace kindling
