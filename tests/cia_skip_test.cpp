/*
 * CIA counting skips, including one-shot timers, against the cycle path.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * c++ -std=c++17 -O2 -Wall -Wextra -Werror -o /tmp/cia_skip_test tests/cia_skip_test.cpp
 */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#define SYSDEPS_H
#define CPU_C64_H
#define CPU_1541_H
#define VIC_H
#define PREFS_H
#define FRODO_SC

class MOS6510 {
public:
	void TriggerCIAIRQ() {}
	void ClearCIAIRQ() {}
	void TriggerNMI() {}
	void ClearNMI() {}
};
class MOS6502_1541 {
public:
	uint8_t CalcIECLines() const { return 0x38; }
	void TriggerIECInterrupt() {}
};
class MOS6569 {
public:
	void ChangedVA(uint8_t) {}
	void TriggerLightpen() {}
};

#include "../src/CIA_SC.cpp"

class TestCIA : public MOS6526 {
public:
	TestCIA() : MOS6526(nullptr) { Reset(); }
	uint8_t read(uint8_t reg) { catch_up(); return read_register(reg); }
	void write(uint8_t reg, uint8_t value) { catch_up(); write_register(reg, value); }
	bool line = false;
	unsigned edges = 0;
private:
	void trigger_irq() override { if (!line) ++edges; line = true; }
	void clear_irq() override { line = false; }
};

static uint32_t random_state = 0x65266526;
static uint32_t random_u32()
{
	random_state ^= random_state << 13;
	random_state ^= random_state >> 17;
	random_state ^= random_state << 5;
	return random_state;
}

struct Fixture {
	TestCIA ref, fast;
	uint64_t cycles = 0;

	[[noreturn]] void fail(const char *field) const
	{
		std::fprintf(stderr, "%s differs at cycle %llu, RNG %08x\n", field,
		             static_cast<unsigned long long>(cycles), random_state);
		std::exit(1);
	}

	void step(unsigned count)
	{
		while (count--) {
			ref.EmulateCycle();
			fast.EmulateCycleFast();
			++cycles;
			if (ref.line != fast.line || ref.edges != fast.edges) fail("IRQ");
		}
	}

	void check()
	{
		MOS6526State a{}, b{};
		ref.GetState(&a); fast.GetState(&b);
#define SAME(field) if (a.field != b.field) fail(#field)
		SAME(pra); SAME(prb); SAME(ddra); SAME(ddrb);
		SAME(ta_lo); SAME(ta_hi); SAME(tb_lo); SAME(tb_hi);
		SAME(tod_10ths); SAME(tod_sec); SAME(tod_min); SAME(tod_hr);
		SAME(sdr); SAME(int_flags); SAME(cra); SAME(crb);
		SAME(ta_latch); SAME(tb_latch); SAME(ta_pb_toggle); SAME(tb_pb_toggle);
		SAME(ltc_10ths); SAME(ltc_sec); SAME(ltc_min); SAME(ltc_hr);
		SAME(alm_10ths); SAME(alm_sec); SAME(alm_min); SAME(alm_hr);
		SAME(int_mask); SAME(tod_counter); SAME(tod_halted); SAME(tod_latched); SAME(tod_alarm);
		SAME(ta_output); SAME(tb_output); SAME(ta_count_delay); SAME(tb_count_delay);
		SAME(ta_load_delay); SAME(tb_load_delay); SAME(ta_oneshot_delay); SAME(tb_oneshot_delay);
		SAME(sdr_shift_counter); SAME(set_ir_delay); SAME(clear_ir_delay); SAME(irq_delay);
		SAME(trigger_tb_bug);
#undef SAME
	}

	void write(uint8_t reg, uint8_t value)
	{
		ref.write(reg, value); fast.write(reg, value);
	}
	void read(uint8_t reg)
	{
		if (ref.read(reg) != fast.read(reg)) fail("register read");
	}
};

static void boundaries()
{
	const uint16_t counts[] = {0, 1, 2, 3, 7, 8, 255, 256, 65535};
	for (unsigned mode_a : {0u, 8u}) {
		for (unsigned mode_b : {0u, 8u, 0x20u, 0x40u, 0x60u}) {
			for (uint16_t ta : counts) {
				for (uint16_t tb : counts) {
					Fixture f;
					f.write(4, ta); f.write(5, ta >> 8);
					f.write(6, tb); f.write(7, tb >> 8);
					f.write(13, 0x9f);
					f.write(14, mode_a | 1);
					f.write(15, mode_b | 1);
					f.step(8); f.check();
					f.step(1); f.check();
					f.step(65540); f.check();
					for (unsigned reg = 0; reg < 16; ++reg) {
						f.step(11);
						f.read(reg);
					}
					f.check();
				}
			}
		}
	}
}

static void interruptions()
{
	for (unsigned timer = 0; timer < 2; ++timer) {
		for (unsigned reg = 0; reg < 16; ++reg) {
			for (uint8_t value : {0, 1, 8, 0x11, 0x19, 0x7f, 0x80, 0xff}) {
				Fixture f;
				f.write(4 + timer * 2, 0xff);
				f.write(5 + timer * 2, 0xff);
				f.write(14 + timer, 9);
				f.step(1000);
				f.write(reg, value);
				f.step(17); f.check();
				f.step(1000);
				f.read(reg);
				f.step(17); f.check();
			}
		}
	}
}

static void random_sequences()
{
	Fixture f;
	for (unsigned n = 0; n < 30000; ++n) {
		switch (random_u32() % 9) {
			case 0: case 1:
				f.write(random_u32() & 15, random_u32());
				break;
			case 2:
				f.read(random_u32() & 15);
				break;
			case 3:
				f.ref.TriggerFlagLine(); f.fast.TriggerFlagLine();
				break;
			case 4:
				f.ref.CountTOD(); f.fast.CountTOD();
				break;
			case 5: {
				MOS6526State s{};
				f.ref.GetState(&s);
				f.step(random_u32() & 1023);
				f.ref.SetState(&s); f.fast.SetState(&s);
				break;
			}
			case 6:
				f.ref.Reset(); f.fast.Reset();
				break;
			default:
				f.step(random_u32() & 65535);
				break;
		}
		f.step(random_u32() & 31);
		if ((n & 31) == 0) f.check();
	}
	f.check();
}

int main()
{
	boundaries();
	interruptions();
	random_sequences();
	std::puts("CIA skip: one-shot/continuous state and cycle-exact IRQs agree");
}
