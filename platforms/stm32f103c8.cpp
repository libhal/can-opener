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
import hal.util;
import hal.arm_mcu.stm32f1;
import hal.arm_mcu.cortex_m;

namespace {
/**
 * @brief Read or write the memory-mapped registers at an address
 *
 * @tparam T - the registers' layout
 * @param p_address - the first register's address
 * @return the registers
 */
template<typename T>
T& registers_at(std::uintptr_t p_address)
{
  // NOLINTNEXTLINE(performance-no-int-to-ptr): the address is a register's
  return *reinterpret_cast<T*>(p_address);  // NOLINT(*-reinterpret-cast)
}

// RM0008 Rev 21, 10.3: the external interrupt controller
struct exti_registers
{
  hal::u32 volatile interrupt_mask;
  hal::u32 volatile event_mask;
  hal::u32 volatile rising_trigger;
  hal::u32 volatile falling_trigger;
  hal::u32 volatile software_interrupt;
  hal::u32 volatile pending;
};

/**
 * @brief Run the console at the host's serial rate: 115,200 or 2,000,000 baud
 *
 * Tools written for older firmware use 115,200 baud, and keep working. Newer
 * tools can use 2,000,000 baud, fast enough to forward every frame of a busy
 * 1 Mbit/s bus.
 *
 * The rate is measured from the line, not set by a command. Once RX (PA10) has
 * been idle for 20 ms, the next falling edge interrupts, and the interrupt
 * watches the line for up to 40 µs:
 *
 * - Two low pulses that start and end within it, each shorter than 6.5 µs,
 *   mean 2,000,000 baud. A bit lasts 0.5 µs there, and the longest low pulse
 *   in a byte, a start bit and 8 zero bits, lasts 4.5 µs.
 * - A low pulse that lasts 6.5 µs means 115,200 baud, where every low pulse
 *   lasts at least one 8.68 µs bit.
 *
 * Pulses already under way when the interrupt starts don't count as short:
 * the interrupt doesn't know when they began.
 *
 * The byte the rate is measured on is garbled, and the garbage holds no `\r`,
 * so it joins the next line: that line is answered with a bell. A host that
 * sends `\r\r` first loses nothing.
 */
class rate_matching_serial final : public hal::serial
{
public:
  /**
   * @param p_usart - USART1, with RX on PA10
   */
  explicit rate_matching_serial(hal::stm32f1::usart& p_usart
                                [[clang::lifetimebound]])
    : m_usart(&p_usart)
  {
    s_serial = this;
    start_cycle_counter();
    auto& exti = registers_at<exti_registers>(0x4001'0400);
    // AFIO's EXTICR3 connects EXTI line 10 to PA10 at reset, and nothing here
    // changes it.
    hal::bit_modify(exti.falling_trigger).set<rx_line>();
    hal::cortex_m::enable_interrupt(hal::stm32f1::irq::exti15_10,
                                    &rate_matching_serial::measure_rate);
  }

  rate_matching_serial(rate_matching_serial const&) = delete;
  rate_matching_serial& operator=(rate_matching_serial const&) = delete;
  rate_matching_serial(rate_matching_serial&&) = delete;
  rate_matching_serial& operator=(rate_matching_serial&&) = delete;

private:
  // RM0008 Rev 21, 9.2.3: GPIOA's input data register
  static constexpr std::uintptr_t gpioa_input = 0x4001'0808;
  static constexpr auto rx_line = hal::bit_mask::from<10>();
  // The CPU runs at 72 MHz (see initialize_platform())
  static constexpr hal::u32 cycles_per_microsecond = 72;

  /// The DWT's cycle counter (Armv7-M Architecture Reference Manual, C1.8)
  static hal::u32 cycles()
  {
    return registers_at<hal::u32 volatile>(0xE000'1004);
  }

  /// Start the cycle counter. A debugger that disconnects can stop it, so this
  /// runs before each measurement.
  static void start_cycle_counter()
  {
    constexpr auto trace_enable = hal::bit_mask::from<24>();
    constexpr auto cycle_counter_enable = hal::bit_mask::from<0>();
    hal::bit_modify(registers_at<hal::u32 volatile>(0xE000'EDFC))
      .set<trace_enable>();
    hal::bit_modify(registers_at<hal::u32 volatile>(0xE000'1000))
      .set<cycle_counter_enable>();
  }

  static bool rx_is_low()
  {
    return not hal::bit_is_set<rx_line>(
      registers_at<hal::u32 volatile>(gpioa_input));
  }

  /// The EXTI15_10 interrupt: measure the rate, then wait for the next idle
  static void measure_rate()
  {
    constexpr hal::u32 window = 40 * cycles_per_microsecond;
    constexpr hal::u32 long_low = (13 * cycles_per_microsecond) / 2;
    constexpr int short_lows_needed = 2;

    auto& exti = registers_at<exti_registers>(0x4001'0400);
    hal::bit_modify(exti.interrupt_mask).clear<rx_line>();
    exti.pending = rx_line.value<hal::u32>();  // Writing 1 clears it

    auto const start = cycles();
    auto low_start = start;
    bool was_low = rx_is_low();
    // Whether the current low pulse started after `start`
    bool seen_start = false;
    int short_lows = 0;
    // Unsigned, so the differences are right across the counter's wrap
    for (auto now = start; (now - start) < window; now = cycles()) {
      bool const low = rx_is_low();
      if (low and not was_low) {
        low_start = now;
        seen_start = true;
      } else if (not low and was_low and seen_start) {
        short_lows++;
        if (short_lows == short_lows_needed) {
          s_serial->baud_rate(fast_baud_rate);
          return;
        }
      }
      if (low and ((now - low_start) >= long_low)) {
        s_serial->baud_rate(legacy_baud_rate);
        return;
      }
      was_low = low;
    }
  }

  static constexpr auto legacy_baud_rate = 115'200 * mp_units::si::hertz;
  static constexpr auto fast_baud_rate = 2'000'000 * mp_units::si::hertz;

  void baud_rate(hal::hertz p_baud_rate)
  {
    if (m_settings.baud_rate != p_baud_rate) {
      m_settings.baud_rate = p_baud_rate;
      m_usart->configure(m_settings);
    }
  }

  void driver_configure(settings const& p_settings) override
  {
    m_usart->configure(p_settings);
    m_settings = p_settings;
  }

  void driver_write(mem::scatter_span<hal::byte const> p_data) override
  {
    m_usart->write(p_data);
  }

  hal::circular_span<hal::byte const> driver_receive_buffer() override
  {
    return m_usart->receive_buffer();
  }

  /// Also arms the measurement once RX has been idle for 20 ms. The host
  /// checks for bytes every millisecond.
  hal::usize driver_receive_count() override
  {
    constexpr hal::u32 idle = 20'000 * cycles_per_microsecond;

    auto const count = m_usart->receive_count();
    auto const now = cycles();
    auto& exti = registers_at<exti_registers>(0x4001'0400);
    if (count != m_count) {
      m_count = count;
      m_last_receive = now;
    } else if (((now - m_last_receive) >= idle) and
               not hal::bit_is_set<rx_line>(exti.interrupt_mask)) {
      start_cycle_counter();
      exti.pending = rx_line.value<hal::u32>();  // Writing 1 clears it
      hal::bit_modify(exti.interrupt_mask).set<rx_line>();
    }
    return count;
  }

  static inline rate_matching_serial* s_serial = nullptr;

  hal::stm32f1::usart* m_usart;
  settings m_settings{};
  hal::usize m_count = 0;
  hal::u32 m_last_receive = 0;
};
}  // namespace

namespace resources {
hal::static_ref<hal::output_pin> status_led()
{
  static hal::stm32f1::output_pin led({ .port = 'C', .pin = 13 });
  return led;
}

hal::static_ref<hal::serial> console()
{
  static std::array<hal::byte, 2048> receive_buffer{};
  // Starts at 115,200 baud, hal::serial::settings' default
  static hal::stm32f1::usart usart1(hal::stm32f1::peripheral::usart1,
                                    receive_buffer);
  static rate_matching_serial console(usart1);
  return console;
}

namespace {
hal::static_ref<hal::stm32f1::can> can_device()
{
  static hal::no_op_lock single_context;
  static std::array<hal::can_message, 128> receive_buffer{};
  // PB8/PB9: the CAN pins on the MicroMod connector. The default, PA11/PA12,
  // are the USB pins.
  static hal::stm32f1::can can1(single_context,
                                receive_buffer,
                                { .pins = hal::stm32f1::can_pins::pb9_pb8 });
  return can1;
}
}  // namespace

hal::static_ref<hal::can_transceiver> can_transceiver()
{
  return can_device();
}

hal::static_ref<hal::can_bus_manager> can_bus_manager()
{
  static hal::stm32f1::can::bus_manager bus_manager(can_device());
  return bus_manager;
}
}  // namespace resources

void initialize_platform()
{
  hal::cortex_m::initialize_interrupts<hal::stm32f1::irq::max>();

  // Run the MCU at its maximum clock speed: the 8 MHz crystal times 9 gives
  // 72 MHz. CAN1 runs from APB1 at 36 MHz, which divides evenly into every
  // slcan baud rate.
  hal::stm32f1::configure_clocks(hal::stm32f1::clock_tree{
    .high_speed_external = 8 * mp_units::si::unit_symbols::MHz,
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
  // CPU cycles. The waiter installs itself when constructed.
  static hal::cortex_m::systick_timer timer(
    hal::stm32f1::frequency(hal::stm32f1::peripheral::cpu));
  static hal::cortex_m::wfi_waiter waiter(timer);
}
