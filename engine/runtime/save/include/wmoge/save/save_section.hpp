// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/save/save_reader.hpp>
#include <wmoge/save/save_snapshot.hpp>
#include <wmoge/save/save_writer.hpp>

namespace wmoge::save {

    /**
     * @brief Data that one system contributes to save games.
     *
     * Register it with SaveSystem during initialization and remove it before it is destroyed. Sections must not depend
     * on the order in which they are captured or decoded.
     */
    class SaveSection {
    public:
        virtual ~SaveSection() = default;

        /** @brief Return the unique and permanent name, such as "game.facts". */
        [[nodiscard]] virtual StringView get_name() const noexcept = 0;

        /** @brief Return the version of the contents. Every released version must remain readable. */
        [[nodiscard]] virtual u32 get_version() const noexcept = 0;

        /** @brief Copy the data. Runs in a frame job in parallel to other sections. Never encode, wait or read files. */
        virtual void capture(SaveSnapshot& snapshot) noexcept = 0;

        /** @brief Write the snapshot. Runs in the background while the game continues, so use nothing else. */
        virtual Status encode(const SaveSnapshot& snapshot, SaveWriter& writer) noexcept = 0;

        /** @brief Replace the data on the main thread. A failure fails the load. */
        virtual Status decode(SaveReader& reader, u32 version) noexcept = 0;

        /** @brief Return to the initial state, for a new game or a save without this section. */
        virtual void reset() noexcept = 0;
    };

} // namespace wmoge::save
