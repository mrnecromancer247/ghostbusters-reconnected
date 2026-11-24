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
#pragma once

#include <rex/types.h>

#include <array>
#include <map>
#include <string>

namespace gbmp::stats {

using rex::u16;
using rex::u32;
using rex::u64;
using rex::u8;

using UserData = std::array<u8, 16>;  // XUSER_DATA, guest layout

/** Stored value of a column; false when none is stored. */
bool Get(u64 xuid, u32 view, u16 column, UserData& out);
/** Stores a value (in memory and on disk). */
void Set(u64 xuid, u32 view, u16 column, const UserData& value);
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
