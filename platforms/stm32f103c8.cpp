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

// The SparkFun MicroMod STM32F1 processor board (STM32F103C8)

module can_opener;

import std;

import hal;
import hal.arm_mcu.stm32f1;
import hal.arm_mcu.cortex_m;

namespace resources {
hal::static_ref<hal::output_pin> status_led()
{
  static hal::stm32f1::output_pin led({ .port = 'C', .pin = 13 });
  return led;
}

hal::static_ref<hal::serial> console()
{
  using namespace mp_units::si::unit_symbols;

  static std::array<hal::byte, 2048> receive_buffer{};
  // 2,000,000 baud keeps up with a 1 Mbit/s bus carrying 8-byte frames back
  // to back. USART1 runs from APB2 at 72 MHz, which divides into it evenly.
  static hal::stm32f1::usart usart1(
    hal::stm32f1::peripheral::usart1, receive_buffer, { .baud_rate = 2 * MHz });
  return usart1;
}

namespace {
hal::static_ref<hal::stm32f1::can> can_device()
{
  static hal::no_op_lock single_context;
  // PB8/PB9: the CAN pins on the MicroMod connector. The default, PA11/PA12,
  // are the USB pins.
  static hal::stm32f1::can can1(single_context,
                                { .pins = hal::stm32f1::can_pins::pb9_pb8 });
  return can1;
}
}  // namespace

hal::static_ref<hal::can_transceiver> can_transceiver()
{
  static std::array<hal::can_message, 128> receive_buffer{};
  static hal::stm32f1::can::transceiver transceiver(can_device(),
                                                    receive_buffer);
  return transceiver;
}

hal::static_ref<hal::can_bus_manager> can_bus_manager()
{
  static hal::stm32f1::can::bus_manager bus_manager(can_device());
  return bus_manager;
}
}  // namespace resources

void initialize_platform()
{
  using namespace mp_units::si::unit_symbols;

  hal::cortex_m::initialize_interrupts<hal::stm32f1::irq::max>();

  // Run the MCU at its maximum clock speed: the 8 MHz crystal times 9 gives
  // 72 MHz. CAN1 runs from APB1 at 36 MHz, which divides evenly into every
  // slcan baud rate.
  hal::stm32f1::configure_clocks(hal::stm32f1::clock_tree{
    .high_speed_external = 8 * MHz,
    .pll = {
      .enable = true,
      .source = hal::stm32f1::pll_source::high_speed_external,
      .multiply = hal::stm32f1::pll_multiply::multiply_by_9,
    },
    .system_clock = hal::stm32f1::system_clock_select::pll,
    .ahb = {
      .divider = hal::stm32f1::ahb_divider::divide_by_1,
      .apb1 = {
        .divider = hal::stm32f1::apb_divider::divide_by_2,
      },
      .apb2 = {
        .divider = hal::stm32f1::apb_divider::divide_by_1,
      },
    },
  });

  hal::stm32f1::release_jtag_pins();

  // Blocking calls such as hal::sleep_for() sleep the CPU with WFI, woken by
  // SysTick. Constructed after the clocks are configured, since SysTick counts
  // CPU cycles. The waiter installs itself when constructed, and needs a clock.
  static hal::cortex_m::systick_timer timer(
    hal::stm32f1::frequency(hal::stm32f1::peripheral::cpu));
  static hal::cortex_m::dwt_counter wait_clock(
    hal::stm32f1::frequency(hal::stm32f1::peripheral::cpu));
  static hal::cortex_m::wfi_waiter waiter(timer, wait_clock);
}

void reset()
{
  hal::cortex_m::reset();
}
