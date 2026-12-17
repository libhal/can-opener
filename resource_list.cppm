// Copyright 2024 - 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

export module can_opener;

import hal;

export namespace resources {
// Each function returns a driver that the platform file keeps in static
// storage. static_ref proves that at compile time: a non-static object won't
// convert to it.

/// Lit for the millisecond after messages pass through
hal::static_ref<hal::output_pin> status_led();
/// The serial port the host sends slcan commands over
hal::static_ref<hal::serial> console();
/// Sends CAN messages and buffers every message it receives
hal::static_ref<hal::can_transceiver> can_transceiver();
/// Sets the CAN baud rate and rejoins the bus after bus-off
hal::static_ref<hal::can_bus_manager> can_bus_manager();
}  // namespace resources

/// Set up the clocks and the waiter. Implemented by the platform file.
export void initialize_platform();

/// Restart the firmware. Implemented by the platform file.
export [[noreturn]] void reset();
