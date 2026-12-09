/*
 * VIA skipping against the original per-cycle path, including IRQ timing.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * c++ -std=c++17 -O2 -Wall -Wextra -Werror -o /tmp/via_skip_test tests/via_skip_test.cpp
 */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

// Compile the production VIA with only its platform and CPU dependencies stubbed.
#define SYSDEPS_H
#define CPU_1541_H
#define FRODO_SC
#include "../src/VIA.h"

class MOS6502_1541 {
public:
	void TriggerInterrupt(unsigned which)
	{
		if (!lines) {
			delay = 3;
		}
		lines |= 1u << which;
		idle = false;
	}
	void ClearInterrupt(unsigned which) { lines &= ~(1u << which); }

	unsigned lines = 0;
	unsigned delay = 0;
	bool idle = true;
};

#include "../src/VIA_SC.cpp"

static uint32_t random_state = 0x65221541;
static uint32_t random_u32()
{
	random_state ^= random_state << 13;
	random_state ^= random_state >> 17;
	random_state ^= random_state << 5;
	return random_state;
}

struct Fixture {
	MOS6502_1541 ref_cpu, fast_cpu;
	MOS6522 ref[2] = {{&ref_cpu, 0}, {&ref_cpu, 1}};
	MOS6522 fast[2] = {{&fast_cpu, 0}, {&fast_cpu, 1}};
	uint64_t cycles = 0;

	Fixture()
	{
		for (unsigned i = 0; i < 2; ++i) {
			ref[i].Reset();
			fast[i].Reset();
		}
	}

	[[noreturn]] void fail(const char *field) const
	{
		std::fprintf(stderr, "%s differs at cycle %llu, RNG %08x\n", field,
		             static_cast<unsigned long long>(cycles), random_state);
		std::exit(1);
	}

	void step(unsigned count)
	{
		while (count--) {
			// EmulateCycle retains the original slow cycle, never consuming
			// a planned skip. Only the fast instance omits calls.
			ref[0].EmulateCycle();
			ref[1].EmulateCycle();
			fast[0].EmulateCycleFast();
			fast[1].EmulateCycleFast();
			++cycles;
			if (ref_cpu.lines != fast_cpu.lines || ref_cpu.delay != fast_cpu.delay
			 || ref_cpu.idle != fast_cpu.idle) {
				fail("CPU IRQ/wake-up");
			}
			ref_cpu.delay >>= 1;
			fast_cpu.delay >>= 1;
		}
	}

	void check()
	{
		for (unsigned i = 0; i < 2; ++i) {
			MOS6522State a{}, b{};
			ref[i].GetState(&a);
			fast[i].GetState(&b);
#define SAME(field) if (a.field != b.field) fail(#field)
			SAME(pra); SAME(ddra); SAME(prb); SAME(ddrb);
			SAME(t1c); SAME(t1l); SAME(t2c); SAME(t2l);
			SAME(sr); SAME(acr); SAME(pcr); SAME(ifr); SAME(ier);
			SAME(t1_irq_blocked); SAME(t2_irq_blocked);
			SAME(t1_load_delay); SAME(t2_load_delay);
			SAME(t2_input_delay); SAME(irq_delay);
#undef SAME
		}
	}

	void write(unsigned chip, unsigned reg, uint8_t value)
	{
		ref[chip].WriteRegister(reg, value);
		fast[chip].WriteRegister(reg, value);
	}

	void read(unsigned chip, unsigned reg)
	{
		if (ref[chip].ReadRegister(reg) != fast[chip].ReadRegister(reg)) {
			fail("register read");
		}
	}

	void ca1(unsigned chip)
	{
		ref[chip].TriggerCA1Interrupt();
		fast[chip].TriggerCA1Interrupt();
	}
};

static void boundaries()
{
	const uint16_t counts[] = {0, 1, 2, 7, 8, 255, 256, 65534, 65535};
	for (unsigned mode : {0u, 0x20u, 0x40u, 0x60u}) {
		for (uint16_t t1 : counts) {
			for (uint16_t t2 : counts) {
				for (unsigned blocked = 0; blocked < 4; ++blocked) {
					Fixture f;
					MOS6522State s{};
					s.acr = mode;
					s.t1c = t1; s.t2c = t2;
					s.t1l = 7; s.t2l = 65535;
					s.t1_irq_blocked = blocked & 1;
					s.t2_irq_blocked = blocked & 2;
					s.ier = 0x60;
					f.ref[0].SetState(&s);
					f.fast[0].SetState(&s);
					f.step(8); f.check();
					f.step(1); f.check();
					f.step(65540); f.check();
					// Observe timer reload/underflow and clear-on-read IRQs.
					for (unsigned reg = 0; reg < 16; ++reg) {
						f.step(13);
						f.read(0, reg);
					}
					f.check();
				}
			}
		}
	}
}

static void interruptions()
{
	for (unsigned reg = 0; reg < 16; ++reg) {
		for (unsigned value : {0u, 1u, 0x20u, 0x40u, 0x7fu, 0x80u, 0xffu}) {
			Fixture f;
			f.step(1000);
			f.write(0, reg, value);
			f.step(17);
			f.check();
			f.step(100);
			f.read(1, reg);
			f.step(17);
			f.check();
		}
	}

	Fixture f;
	for (unsigned i = 0; i < 2; ++i) {
		f.write(i, 12, 1);
		f.write(i, 14, 0x82);
	}
	f.step(1000);
	f.ca1(0);
	f.step(1); f.check();
	f.step(1); f.check();
	f.ca1(1);
	f.step(1000);
	f.read(0, 1);
	f.step(1); f.check(); // VIA 2 must keep the shared CPU IRQ asserted.
	f.read(1, 1);
	f.step(1); f.check();

	// Reset and restore while a long skip is in progress.
	f.step(100);
	MOS6522State saved{};
	f.ref[0].GetState(&saved);
	f.step(100);
	f.ref[0].Reset(); f.fast[0].Reset();
	f.step(100); f.check();
	f.step(100);
	f.ref[0].SetState(&saved); f.fast[0].SetState(&saved);
	f.step(65540); f.check();
}

static void random_sequences()
{
	Fixture f;
	for (unsigned n = 0; n < 100000; ++n) {
		const unsigned chip = random_u32() & 1;
		const unsigned reg = random_u32() & 15;
		const uint8_t value = random_u32();
		switch (random_u32() % 9) {
			case 0: case 1:
				f.write(chip, reg, value);
				break;
			case 2:
				f.read(chip, reg);
				break;
			case 3:
				f.ca1(chip);
				break;
			case 4:
				f.ref[chip].SetPAIn(value); f.fast[chip].SetPAIn(value);
				f.ref[chip].SetPBIn(~value); f.fast[chip].SetPBIn(~value);
				break;
			case 5: {
				MOS6522State s{};
				f.ref[chip].GetState(&s);
				f.step(random_u32() & 1023);
				f.ref[chip].SetState(&s); f.fast[chip].SetState(&s);
				break;
			}
			case 6:
				f.ref[chip].Reset(); f.fast[chip].Reset();
				break;
			default:
				f.step(random_u32() & 65535);
				break;
		}
		f.step(random_u32() & 31);
		if ((n & 31) == 0) {
			f.check();
		}
	}
	f.check();
}

int main()
{
	boundaries();
	interruptions();
	random_sequences();
	std::puts("VIA skip: state, register observations and cycle-exact IRQs agree");
}
