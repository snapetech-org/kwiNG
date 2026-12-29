// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

#[unsafe(no_mangle)]
pub extern "C" fn kwing_slint_run() {
    kwing_slint_client::run();
}
