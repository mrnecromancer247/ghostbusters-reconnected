// gbmp - local Xbox LIVE statistics store (step 5.3c).
//
// Without LIVE servers, XSessionWriteStats has nowhere to go and XUserReadStats returns nothing.
// This store keeps the last written value of every (view, column) per XUID in
// <app.user_root>/gbmp_stats/<XUID>.txt and answers reads from it.
// Values are XUSER_DATA (16 bytes, guest layout: type byte, padding, 8-byte value union).
// Keys are (view, attribute id). XSessionWriteStats sends property ids; the title's stats schema
// (XDBF section XVC2 in the XEX resources, read from <title.game_root>/default.xex) maps each
// view's property id to its attribute (column) id. Every column of this title aggregates as LAST,
// so "last value wins" matches the schema. See reports/step5_net.md 5.3c.
// In a match only the host reads every player's statistics (as from the LIVE servers), and every
// machine writes all players' at the end of a job: each machine keeps only its own player's on disk and
// sends them to its peers (SetRemote) (reports/achievements_test.md).
#pragma once

#include <rex/types.h>

#include <array>
#include <map>
#include <string>
#include <vector>

namespace gbmp::stats {

using rex::u16;
using rex::u32;
using rex::u64;
using rex::u8;

using UserData = std::array<u8, 16>;  // XUSER_DATA, guest layout

/** A stored value: view, column (attribute id), XUSER_DATA. */
struct Value {
  u32 view;
  u16 column;
  UserData data;
};

/** Stored value of a column; false when none is stored. */
bool Get(u64 xuid, u32 view, u16 column, UserData& out);
/**
 * Stores a value: in memory, and on disk unless the XUID is a remote player's (SetRemote), whose
 * values live on that player's machine.
 */
void Set(u64 xuid, u32 view, u16 column, const UserData& value);
/** Set for a whole write (XSessionWriteStats): the file is written once, not once a value. */
void SetAll(u64 xuid, const std::vector<Value>& values);
/** All stored values of an XUID (own: from disk at first use). */
std::vector<Value> All(u64 xuid);
/**
 * Values another player's machine sent for its own XUID (gbmp_transport, "GBMS"): kept in memory only
 * and answered to XUserReadStats instead of anything this machine stored for that XUID before. The
 * first call for an XUID drops those. Returns true when something changed.
 */
bool SetRemote(u64 xuid, const std::vector<Value>& values);
/** Whether the XUID's values came from its player's machine (SetRemote). */
bool IsRemote(u64 xuid);
/** Writes the in-memory state of an XUID to disk (also done on every Set). */
void Flush(u64 xuid);
/** Attribute (column) id of a property in a view from the XVC2 schema; false when unknown. */
bool AttributeOf(u32 view, u32 property_id, u16& attribute);
/** Number of views in the loaded schema (0 when it could not be read). */
size_t SchemaViews();
/** Number of stored columns for an XUID (all views). */
size_t Count(u64 xuid);
/** Path of the store directory (for logs). */
std::string Directory();

}  // namespace gbmp::stats
