#include <stddef.h>
#include <m6502.h>
#include <stdio.h>
#include <string.h>

m6502_error_t m6502_init(m6502_t* cpu, const m6502_bus_t* bus, const m6502_config_t* config) {
    if (cpu == NULL || bus == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    if (bus->read == NULL || bus->write == NULL) {
        return M6502_ERROR_INVALID_BUS;
    }

    /* The literal is built before assignment, so bus and config may point into *cpu. */
    *cpu = (m6502_t){
        .bus = *bus,
        .config.unstable_magic =
            config == NULL ? M6502_DEFAULT_UNSTABLE_MAGIC : config->unstable_magic,
        .config.quiet_held_reads = config != NULL && config->quiet_held_reads,
        .regs.p = UINT8_C(0x24),
        .rdy = true,
        .initialized = true,
    };
    return M6502_OK;
}

/* The initialized check is best-effort: it cannot vouch for a struct holding stack garbage. */
static m6502_error_t validate_cpu(const m6502_t* cpu) {
    if (cpu == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    if (!cpu->initialized) {
        return M6502_ERROR_NOT_INITIALIZED;
    }
    return M6502_OK;
}

/* For calls with a required output: a null one is reported before the CPU is examined. */
static m6502_error_t validate_call(const m6502_t* cpu, const void* out) {
    return out == NULL ? M6502_ERROR_NULL_ARGUMENT : validate_cpu(cpu);
}

m6502_error_t m6502_reset(m6502_t* cpu) {
    m6502_error_t error = validate_cpu(cpu);

    if (error != M6502_OK) {
        return error;
    }

    // Registers keep their values and the input lines stay as the host is driving them.
    cpu->jammed = false;
    cpu->high_fixed = false;
    cpu->mask_lost = false;
    cpu->held = false;
    cpu->so_blocked = false;
    cpu->interrupting = false;
    cpu->irq_seen = false;
    cpu->irq_due = false;
    cpu->nmi_seen = false;
    cpu->nmi_due = false;
    cpu->reset_pending = true;
    cpu->nmi_pending = false;
    cpu->addr = 0;
    cpu->base = 0;
    cpu->opcode = 0;
    cpu->step = 0;
    cpu->data = 0;

    return M6502_OK;
}

/* U (bit 5) always reads as 1. B (bit 4) is no register bit; it exists only in pushed copies. */
static uint8_t normalized_status(uint8_t status) {
    return (uint8_t)((status | UINT8_C(0x20)) & (uint8_t)~UINT8_C(0x10));
}

/*
 * A held read still reaches the bus: an NMOS 6502 stalled by RDY repeats the access. Returns false
 * for a held cycle, and the caller must then change nothing so that the next tick reads again.
 */
static bool read_cycle(m6502_t* cpu, uint16_t addr, m6502_access_kind_t access,
                       m6502_cycle_info_t* cycle_out, uint8_t* data) {
    /* A quiet CPU makes no access in a held cycle; the caller ignores the data of one anyway. */
    *data = cpu->rdy || !cpu->config.quiet_held_reads
                ? cpu->bus.read(cpu->bus.context, addr, access)
                : UINT8_C(0);

    cpu->cycles += UINT64_C(1);
    cpu->held = !cpu->rdy;
    if (cycle_out != NULL) {
        *cycle_out = (m6502_cycle_info_t){
            .cycle = cpu->cycles,
            .addr = addr,
            .data = *data,
            .rw = M6502_BUS_READ,
            .access = access,
            .sync = access == M6502_ACCESS_OPCODE_FETCH,
            .held = !cpu->rdy,
        };
    }
    return cpu->rdy;
}

/* RDY does not stall writes: an NMOS 6502 only waits on a read. */
static void write_cycle(m6502_t* cpu, uint16_t addr, uint8_t data, m6502_access_kind_t access,
                        m6502_cycle_info_t* cycle_out) {
    cpu->bus.write(cpu->bus.context, addr, data, access);

    cpu->cycles += UINT64_C(1);
    cpu->held = false;
    if (cycle_out != NULL) {
        *cycle_out = (m6502_cycle_info_t){
            .cycle = cpu->cycles,
            .addr = addr,
            .data = data,
            .rw = M6502_BUS_WRITE,
            .access = access,
        };
    }
}

/*
 * NMOS RESET is the interrupt entry sequence with writes suppressed, which is why it reads the
 * stack and still moves SP down by three.
 */
static m6502_tick_result_t tick_reset(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    m6502_access_kind_t access;
    uint16_t addr;
    uint8_t data;
    uint8_t step = cpu->step;

    if (step < 2) {
        addr = cpu->regs.pc;
        access = M6502_ACCESS_DUMMY;
    } else if (step < 5) {
        addr = (uint16_t)(UINT16_C(0x0100) | cpu->regs.sp);
        access = M6502_ACCESS_STACK;
    } else {
        addr = step == 5 ? UINT16_C(0xFFFC) : UINT16_C(0xFFFD);
        access = M6502_ACCESS_VECTOR;
    }

    /* I is set by the first reset tick, even one that RDY holds (SPECS 6.4). */
    if (step == 0) {
        cpu->regs.p = normalized_status((uint8_t)(cpu->regs.p | UINT8_C(0x04)));
    }

    if (!read_cycle(cpu, addr, access, cycle_out, &data)) {
        return M6502_TICK_PROGRESS;
    }

    if (step >= 2 && step < 5) {
        cpu->regs.sp = (uint8_t)(cpu->regs.sp - UINT8_C(1));
    } else if (step == 5) {
        /* PC changes only once both vector bytes have arrived. */
        cpu->addr = data;
    } else if (step == 6) {
        cpu->regs.pc = (uint16_t)(((uint16_t)data << 8) | cpu->addr);
        cpu->reset_pending = false;
        cpu->step = 0;
        return M6502_TICK_RESET_COMPLETE;
    }

    cpu->step = (uint8_t)(step + 1U);
    return M6502_TICK_PROGRESS;
}

/* cpu->step counts the completed cycles of the instruction in progress; 0 means fetch next. */
/*
 * A jammed CPU only reads, until reset: the byte after the opcode, then $FFFF, $FFFE twice and
 * $FFFF from then on (SPECS.md 10.7). step stops at the last of these.
 */
static m6502_tick_result_t tick_jam(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    const uint16_t addr = cpu->step == 1                      ? cpu->regs.pc
                          : cpu->step == 3 || cpu->step == 4 ? UINT16_C(0xFFFE)
                                                             : UINT16_C(0xFFFF);
    uint8_t discarded;

    if (read_cycle(cpu, addr, M6502_ACCESS_JAM, cycle_out, &discarded) && cpu->step < 5) {
        cpu->step = (uint8_t)(cpu->step + 1U);
    }
    return M6502_TICK_JAMMED;
}

static m6502_tick_result_t tick_fetch(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t opcode;

    if (read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_OPCODE_FETCH, cycle_out, &opcode)) {
        /* A due interrupt discards the opcode, leaves PC on it and runs BRK's sequence. */
        if (cpu->irq_due || cpu->nmi_due) {
            cpu->interrupting = true;
            cpu->opcode = 0x00;
            cpu->step = 1;
            return M6502_TICK_PROGRESS;
        }
        cpu->opcode = opcode;
        cpu->mask_lost = false;
        cpu->regs.pc = (uint16_t)(cpu->regs.pc + UINT16_C(1));
        cpu->step = 1;
        if (m6502_get_opcode_info(opcode)->op == M6502_OP_KIL) {
            cpu->jammed = true;
            return M6502_TICK_JAMMED;
        }
    }
    return M6502_TICK_PROGRESS;
}

/* Loads and most other results set Z and N from the value and leave every other flag alone. */
static void set_nz(m6502_t* cpu, uint8_t value) {
    uint8_t p = (uint8_t)(cpu->regs.p & (uint8_t)~UINT8_C(0x82));

    if (value == 0) {
        p |= UINT8_C(0x02);
    }
    /* N is bit 7 of P, the same bit as the value's sign. */
    cpu->regs.p = (uint8_t)(p | (value & UINT8_C(0x80)));
}

/*
 * A compare is a subtraction that keeps only the flags: C means no borrow, and N and Z come from
 * the returned difference. V and the registers are untouched, and decimal mode has no effect.
 */
static uint8_t compare(m6502_t* cpu, uint8_t reg, uint8_t value) {
    uint8_t p = (uint8_t)(cpu->regs.p & (uint8_t)~UINT8_C(0x01));

    cpu->regs.p = (uint8_t)(reg >= value ? p | UINT8_C(0x01) : p);
    return (uint8_t)(reg - value);
}

/* BIT copies bits 7 and 6 of the value into N and V, but takes Z from the AND with A. */
static void test_bits(m6502_t* cpu, uint8_t value) {
    uint8_t p = (uint8_t)(cpu->regs.p & (uint8_t)~UINT8_C(0xC2));

    if ((cpu->regs.a & value) == 0) {
        p |= UINT8_C(0x02);
    }
    cpu->regs.p = (uint8_t)(p | (value & UINT8_C(0xC0)));
}

/*
 * Binary addition. V means the two inputs had the same sign and the result does not. SBC is the
 * same adder fed the complement of the value, so C then means no borrow.
 */
static void add_with_carry(m6502_t* cpu, uint8_t value) {
    const uint8_t a = cpu->regs.a;
    const unsigned sum = (unsigned)a + value + (cpu->regs.p & 0x01U);
    uint8_t p = (uint8_t)(cpu->regs.p & 0xBEU);

    if (sum > 0xFFU) {
        p |= 0x01U;
    }
    if (((a ^ sum) & (value ^ sum) & 0x80U) != 0) {
        p |= 0x40U;
    }
    cpu->regs.p = p;
    cpu->regs.a = (uint8_t)sum;
    set_nz(cpu, cpu->regs.a);
}

/*
 * NMOS decimal ADC. The flags are not those of the decimal answer: Z follows the binary sum, and N
 * and V the sum after only the low digit has been adjusted. Invalid BCD digits are not rejected.
 */
static void add_decimal(m6502_t* cpu, uint8_t value) {
    const unsigned a = cpu->regs.a;
    const unsigned carry = cpu->regs.p & 0x01U;
    unsigned low = (a & 0x0FU) + (value & 0x0FU) + carry;
    unsigned sum;
    uint8_t p = (uint8_t)(cpu->regs.p & 0x3CU);

    if (low > 9U) {
        low = ((low + 6U) & 0x0FU) + 0x10U;
    }
    sum = (a & 0xF0U) + (value & 0xF0U) + low;
    if (((a + value + carry) & 0xFFU) == 0) {
        p |= 0x02U;
    }
    p |= (uint8_t)(sum & 0x80U);
    if (((a ^ sum) & (value ^ sum) & 0x80U) != 0) {
        p |= 0x40U;
    }
    if (sum >= 0xA0U) {
        sum += 0x60U;
    }
    if (sum > 0xFFU) {
        p |= 0x01U;
    }
    cpu->regs.p = p;
    cpu->regs.a = (uint8_t)sum;
}

/* NMOS SBC sets every flag from the binary subtraction; decimal mode only changes A. */
static void subtract_with_carry(m6502_t* cpu, uint8_t value) {
    const int a = cpu->regs.a;
    const int borrow = (cpu->regs.p & 0x01U) == 0;
    int low;
    int result;

    add_with_carry(cpu, (uint8_t)~value);
    if ((cpu->regs.p & 0x08U) == 0) {
        return;
    }
    low = (a & 0x0F) - (value & 0x0F) - borrow;
    if (low < 0) {
        low = ((low - 6) & 0x0F) - 0x10;
    }
    result = (a & 0xF0) - (value & 0xF0) + low;
    if (result < 0) {
        result -= 0x60;
    }
    cpu->regs.a = (uint8_t)((unsigned)result & 0xFFU);
}

/* ADC in whichever mode D selects. */
static void add(m6502_t* cpu, uint8_t value) {
    if ((cpu->regs.p & 0x08U) != 0) {
        add_decimal(cpu, value);
    } else {
        add_with_carry(cpu, value);
    }
}

/* Shifts and rotates put the bit that falls off into C; N and Z come from the result. */
static uint8_t shift_left(m6502_t* cpu, uint8_t value, uint8_t carry_in) {
    const uint8_t result = (uint8_t)((value << 1) | carry_in);

    cpu->regs.p = (uint8_t)((cpu->regs.p & 0xFEU) | (value >> 7));
    set_nz(cpu, result);
    return result;
}

static uint8_t shift_right(m6502_t* cpu, uint8_t value, uint8_t carry_in) {
    const uint8_t result = (uint8_t)((value >> 1) | (carry_in << 7));

    cpu->regs.p = (uint8_t)((cpu->regs.p & 0xFEU) | (value & 0x01U));
    set_nz(cpu, result);
    return result;
}

/* ARR ($6B): AND, then ROR on A, with C and V taken from the adder rather than from the shift. */
static void and_rotate(m6502_t* cpu, uint8_t value) {
    const uint8_t anded = (uint8_t)(cpu->regs.a & value);
    uint8_t result = shift_right(cpu, anded, cpu->regs.p & 0x01U); /* N and Z are final here */
    uint8_t p = (uint8_t)(cpu->regs.p & 0xBEU);

    if ((p & 0x08U) == 0) {
        p |= (uint8_t)((result >> 6) & 0x01U);         /* C is bit 6 */
        p |= (uint8_t)((result ^ ((unsigned)result << 1)) & 0x40U); /* V is bit 6 xor bit 5 */
    } else {
        /* Decimal mode corrects each digit by looking at the value before the rotate. */
        p |= (uint8_t)((anded ^ result) & 0x40U);
        if ((anded & 0x0FU) + (anded & 0x01U) > 5U) {
            result = (uint8_t)((result & 0xF0U) | ((result + 6U) & 0x0FU));
        }
        if ((anded & 0xF0U) + (anded & 0x10U) > 0x50U) {
            p |= 0x01U;
            result = (uint8_t)(result + 0x60U);
        }
    }
    cpu->regs.p = p;
    cpu->regs.a = result;
}

/* What an instruction does with the value it has read. The addressing sequence is separate. */
static void execute_read(m6502_t* cpu, uint8_t value) {
    switch (m6502_get_opcode_info(cpu->opcode)->op) {
        case M6502_OP_LDA:
            cpu->regs.a = value;
            break;
        case M6502_OP_LDX:
            cpu->regs.x = value;
            break;
        case M6502_OP_LDY:
            cpu->regs.y = value;
            break;
        case M6502_OP_AND:
            value &= cpu->regs.a;
            cpu->regs.a = value;
            break;
        case M6502_OP_ORA:
            value |= cpu->regs.a;
            cpu->regs.a = value;
            break;
        case M6502_OP_EOR:
            value ^= cpu->regs.a;
            cpu->regs.a = value;
            break;
        case M6502_OP_CMP:
            value = compare(cpu, cpu->regs.a, value);
            break;
        case M6502_OP_CPX:
            value = compare(cpu, cpu->regs.x, value);
            break;
        case M6502_OP_CPY:
            value = compare(cpu, cpu->regs.y, value);
            break;
        case M6502_OP_BIT:
            test_bits(cpu, value);
            return;
        case M6502_OP_ADC:
            add(cpu, value);
            return;
        case M6502_OP_SBC:
        case M6502_OP_USBC:
            subtract_with_carry(cpu, value);
            return;
        case M6502_OP_LAX:
            cpu->regs.a = value;
            cpu->regs.x = value;
            break;
        case M6502_OP_ANC:
            value &= cpu->regs.a;
            cpu->regs.a = value;
            cpu->regs.p = (uint8_t)((cpu->regs.p & 0xFEU) | (value >> 7)); /* C copies N */
            break;
        case M6502_OP_ALR:
            cpu->regs.a = shift_right(cpu, cpu->regs.a & value, 0);
            return;
        case M6502_OP_ARR:
            and_rotate(cpu, value);
            return;
        case M6502_OP_AXS:
            /* A compare of A & X that keeps the difference. */
            value = compare(cpu, cpu->regs.a & cpu->regs.x, value);
            cpu->regs.x = value;
            break;
        /* The unstable reads follow the canonical profile of SPECS.md 4.5. */
        case M6502_OP_XAA:
            value &= (uint8_t)((cpu->regs.a | cpu->config.unstable_magic) & cpu->regs.x);
            cpu->regs.a = value;
            break;
        case M6502_OP_LXA:
            value &= (uint8_t)(cpu->regs.a | cpu->config.unstable_magic);
            cpu->regs.a = value;
            cpu->regs.x = value;
            break;
        case M6502_OP_LAS:
            value &= cpu->regs.sp;
            cpu->regs.a = value;
            cpu->regs.x = value;
            cpu->regs.sp = value;
            break;
        default:
            return;
    }
    set_nz(cpu, value);
}

static uint8_t store_value(const m6502_t* cpu) {
    switch (m6502_get_opcode_info(cpu->opcode)->op) {
        case M6502_OP_STX:
        case M6502_OP_SHX:
            return cpu->regs.x;
        case M6502_OP_STY:
        case M6502_OP_SHY:
            return cpu->regs.y;
        case M6502_OP_SAX:
        case M6502_OP_AHX:
        case M6502_OP_TAS:
            return (uint8_t)(cpu->regs.a & cpu->regs.x);
        default:
            return cpu->regs.a; /* STA */
    }
}

/* What a read-modify-write instruction makes of the old value. */
static uint8_t execute_modify(m6502_t* cpu, uint8_t value) {
    const uint8_t carry = cpu->regs.p & 0x01U;

    switch (m6502_get_opcode_info(cpu->opcode)->op) {
        case M6502_OP_ASL:
            return shift_left(cpu, value, 0);
        case M6502_OP_LSR:
            return shift_right(cpu, value, 0);
        case M6502_OP_ROL:
            return shift_left(cpu, value, carry);
        case M6502_OP_ROR:
            return shift_right(cpu, value, carry);
        case M6502_OP_SLO:
            /* ASL on memory, then ORA of the result: N and Z follow A, C the shift. */
            value = shift_left(cpu, value, 0);
            cpu->regs.a |= value;
            set_nz(cpu, cpu->regs.a);
            return value;
        case M6502_OP_RLA:
            /* ROL on memory, then AND with the result, flags as for SLO. */
            value = shift_left(cpu, value, carry);
            cpu->regs.a &= value;
            set_nz(cpu, cpu->regs.a);
            return value;
        case M6502_OP_SRE:
            /* LSR on memory, then EOR of the result. */
            value = shift_right(cpu, value, 0);
            cpu->regs.a ^= value;
            set_nz(cpu, cpu->regs.a);
            return value;
        case M6502_OP_RRA:
            /* ROR on memory, then ADC of the result: the bit rotated out is the carry in. */
            value = shift_right(cpu, value, carry);
            add(cpu, value);
            return value;
        case M6502_OP_DCP:
            /* DEC on memory, then CMP with the result. */
            value = (uint8_t)(value - 1U);
            set_nz(cpu, compare(cpu, cpu->regs.a, value));
            return value;
        case M6502_OP_ISC:
            /* INC on memory, then SBC of the result. */
            value = (uint8_t)(value + 1U);
            subtract_with_carry(cpu, value);
            return value;
        case M6502_OP_INC:
            value = (uint8_t)(value + 1U);
            break;
        default: /* DEC */
            value = (uint8_t)(value - 1U);
            break;
    }
    set_nz(cpu, value);
    return value;
}

/* What an instruction does at its effective address, whichever way it got the address. */
typedef enum { OPERATION_READ, OPERATION_WRITE, OPERATION_MODIFY } operation_class_t;

static operation_class_t operation_class(uint8_t opcode) {
    switch (m6502_get_opcode_info(opcode)->op) {
        case M6502_OP_STA:
        case M6502_OP_STX:
        case M6502_OP_STY:
        case M6502_OP_SAX:
        case M6502_OP_SHX:
        case M6502_OP_SHY:
        case M6502_OP_AHX:
        case M6502_OP_TAS:
            return OPERATION_WRITE;
        case M6502_OP_ASL:
        case M6502_OP_LSR:
        case M6502_OP_ROL:
        case M6502_OP_ROR:
        case M6502_OP_INC:
        case M6502_OP_DEC:
        case M6502_OP_SLO:
        case M6502_OP_RLA:
        case M6502_OP_SRE:
        case M6502_OP_RRA:
        case M6502_OP_DCP:
        case M6502_OP_ISC:
            return OPERATION_MODIFY;
        default:
            return OPERATION_READ;
    }
}

/*
 * The cycles at the effective address in cpu->addr; first_step is the step of the first of them.
 * A read or a store takes one. A read-modify-write takes three: it reads the value, writes the same
 * value back while computing the new one, then writes that.
 */
/*
 * The address of the write of SHX, SHY, AHX and TAS (SPECS.md 4.5): if indexing crossed a page, the
 * register ANDed with the unindexed address's high byte plus one replaces the high byte.
 */
static uint16_t masked_address(const m6502_t* cpu) {
    if (((cpu->base ^ cpu->addr) & 0xFF00U) == 0) {
        return cpu->addr;
    }
    const uint8_t masked = (uint8_t)(store_value(cpu) & (uint8_t)((cpu->base >> 8) + 1U));

    return (uint16_t)(((unsigned)masked << 8) | (cpu->addr & 0x00FFU));
}

/* The write of SHX, SHY, AHX and TAS. TAS first loads SP with A & X. */
static void write_masked(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value = store_value(cpu);

    if (m6502_get_opcode_info(cpu->opcode)->op == M6502_OP_TAS) {
        cpu->regs.sp = value;
    }
    const uint8_t masked = (uint8_t)(value & (uint8_t)((cpu->base >> 8) + 1U));

    cpu->addr = masked_address(cpu);
    /* RDY held the read before: the addition has settled by now, and the value goes out whole. */
    write_cycle(cpu, cpu->addr, cpu->mask_lost ? value : masked, M6502_ACCESS_DATA, cycle_out);
    cpu->mask_lost = false;
}

static m6502_tick_result_t tick_access(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                                       uint8_t first_step) {
    const operation_class_t kind = operation_class(cpu->opcode);
    uint8_t value;

    if (kind == OPERATION_WRITE && m6502_get_opcode_info(cpu->opcode)->unstable) {
        write_masked(cpu, cycle_out);
    } else if (kind == OPERATION_WRITE) {
        write_cycle(cpu, cpu->addr, store_value(cpu), M6502_ACCESS_DATA, cycle_out);
    } else if (cpu->step == first_step) {
        if (!read_cycle(cpu, cpu->addr, M6502_ACCESS_DATA, cycle_out, &value)) {
            return M6502_TICK_PROGRESS;
        }
        if (kind == OPERATION_MODIFY) {
            cpu->data = value;
            cpu->step = (uint8_t)(first_step + 1U);
            return M6502_TICK_PROGRESS;
        }
        execute_read(cpu, value);
    } else if (cpu->step == first_step + 1) {
        write_cycle(cpu, cpu->addr, cpu->data, M6502_ACCESS_DUMMY, cycle_out);
        cpu->data = execute_modify(cpu, cpu->data);
        /* The chip adds later than this, so the sum's V also overwrites an SO edge of this cycle. */
        const m6502_operation_t op = m6502_get_opcode_info(cpu->opcode)->op;

        if (op == M6502_OP_RRA || op == M6502_OP_ISC) {
            cpu->so_edge = false;
        }
        cpu->step = (uint8_t)(first_step + 2U);
        return M6502_TICK_PROGRESS;
    } else {
        write_cycle(cpu, cpu->addr, cpu->data, M6502_ACCESS_DATA, cycle_out);
    }
    cpu->step = 0;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/* Reads the next instruction byte. PC moves past it only when the cycle is not held. */
static bool fetch_operand(m6502_t* cpu, m6502_cycle_info_t* cycle_out, uint8_t* value) {
    if (!read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_OPERAND_FETCH, cycle_out, value)) {
        return false;
    }
    cpu->regs.pc = (uint16_t)(cpu->regs.pc + UINT16_C(1));
    return true;
}

/* The operand is the byte after the opcode, so this one read also completes the instruction. */
static m6502_tick_result_t tick_immediate(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (!fetch_operand(cpu, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    execute_read(cpu, value);
    cpu->step = 0;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/* Cycle 2 fetches the address; the high byte of a zero-page address is 0. */
static m6502_tick_result_t tick_zeropage(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step != 1) {
        return tick_access(cpu, cycle_out, 2);
    }
    if (fetch_operand(cpu, cycle_out, &value)) {
        cpu->addr = value;
        cpu->step = 2;
    }
    return M6502_TICK_PROGRESS;
}

/*
 * Cycle 2 fetches the base address. Cycle 3 reads and discards the byte at that unindexed address
 * while the index is added. The result wraps within page zero and is accessed from cycle 4.
 */
static m6502_tick_result_t tick_zeropage_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step >= 3) {
        return tick_access(cpu, cycle_out, 3);
    }
    if (cpu->step == 1) {
        if (fetch_operand(cpu, cycle_out, &value)) {
            cpu->addr = value;
            cpu->step = 2;
        }
    } else if (read_cycle(cpu, cpu->addr, M6502_ACCESS_DUMMY, cycle_out, &value)) {
        const uint8_t index =
            m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ZERO_PAGE_X ? cpu->regs.x
                                                                                     : cpu->regs.y;

        cpu->addr = (uint8_t)(cpu->addr + index);
        cpu->step = 3;
    }
    return M6502_TICK_PROGRESS;
}

/* Cycles 2 and 3 fetch the address, low byte first. */
static m6502_tick_result_t tick_absolute(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step >= 3) {
        return tick_access(cpu, cycle_out, 3);
    }
    if (fetch_operand(cpu, cycle_out, &value)) {
        cpu->addr = cpu->step == 1 ? value : (uint16_t)(cpu->addr | ((uint16_t)value << 8));
        cpu->step = (uint8_t)(cpu->step + 1U);
    }
    return M6502_TICK_PROGRESS;
}

/*
 * The end of an indexed sequence, with cpu->base the unindexed address and cpu->addr the indexed
 * one. The chip first has the index added to the low byte only, so on the cycle numbered by
 * provisional_step it is looking at the base page. A read with no carry is done right there.
 * Otherwise, and always before a write, that cycle is a discarded read and the access follows it.
 */
static m6502_tick_result_t tick_indexed_access(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                                               uint8_t provisional_step) {
    const uint16_t provisional = (uint16_t)((cpu->base & 0xFF00U) | (cpu->addr & 0x00FFU));
    uint8_t discarded;

    if (cpu->step != provisional_step) {
        return tick_access(cpu, cycle_out, (uint8_t)(provisional_step + 1U));
    }
    if (!cpu->high_fixed && provisional == cpu->addr &&
        operation_class(cpu->opcode) == OPERATION_READ) {
        return tick_access(cpu, cycle_out, provisional_step);
    }
    /*
     * The chip fixes the high byte even while RDY holds this read: its repeats use the fixed
     * address, and the discarded read still has to happen once RDY is high. Before the write of
     * SHX, SHY, AHX and TAS the fixed address is already the masked one.
     */
    const bool masked_write = operation_class(cpu->opcode) == OPERATION_WRITE &&
                              m6502_get_opcode_info(cpu->opcode)->unstable;
    const uint16_t fixed = masked_write ? masked_address(cpu) : cpu->addr;

    if (read_cycle(cpu, cpu->high_fixed ? fixed : provisional, M6502_ACCESS_DUMMY, cycle_out,
                   &discarded)) {
        cpu->step = (uint8_t)(provisional_step + 1U);
        cpu->high_fixed = false;
    } else {
        cpu->high_fixed = provisional != cpu->addr;
        cpu->mask_lost = true;
    }
    return M6502_TICK_PROGRESS;
}

/*
 * Cycles 2 and 3 fetch the base address; tick_indexed_access does the rest from cycle 4.
 */
static m6502_tick_result_t tick_absolute_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step < 3) {
        if (!fetch_operand(cpu, cycle_out, &value)) {
            return M6502_TICK_PROGRESS;
        }
        if (cpu->step == 1) {
            cpu->base = value;
        } else {
            const uint8_t index =
                m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ABSOLUTE_X
                    ? cpu->regs.x
                    : cpu->regs.y;

            cpu->base = (uint16_t)(cpu->base | ((uint16_t)value << 8));
            cpu->addr = (uint16_t)(cpu->base + index);
        }
        cpu->step = (uint8_t)(cpu->step + 1U);
        return M6502_TICK_PROGRESS;
    }

    return tick_indexed_access(cpu, cycle_out, 3);
}

/*
 * (zp,X): cycle 3 discards a read of the unindexed pointer while X is added. Cycles 4 and 5 read
 * the pointer, both bytes from page zero. The access starts on cycle 6.
 */
static m6502_tick_result_t tick_indexed_indirect(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case 1:
            if (fetch_operand(cpu, cycle_out, &value)) {
                cpu->addr = value;
                cpu->step = 2;
            }
            break;
        case 2:
            if (read_cycle(cpu, cpu->addr, M6502_ACCESS_DUMMY, cycle_out, &value)) {
                cpu->addr = (uint8_t)(cpu->addr + cpu->regs.x);
                cpu->step = 3;
            }
            break;
        case 3:
            if (read_cycle(cpu, cpu->addr, M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->base = value;
                cpu->step = 4;
            }
            break;
        case 4:
            if (read_cycle(cpu, (uint8_t)(cpu->addr + 1U), M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->addr = (uint16_t)(cpu->base | ((uint16_t)value << 8));
                cpu->step = 5;
            }
            break;
        default:
            return tick_access(cpu, cycle_out, 5);
    }
    return M6502_TICK_PROGRESS;
}

/*
 * (zp),Y: cycles 3 and 4 read the pointer from page zero, then Y is added to it.
 * tick_indexed_access does the rest from cycle 5.
 */
static m6502_tick_result_t tick_indirect_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case 1:
            if (fetch_operand(cpu, cycle_out, &value)) {
                cpu->addr = value;
                cpu->step = 2;
            }
            break;
        case 2:
            if (read_cycle(cpu, cpu->addr, M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->base = value;
                cpu->step = 3;
            }
            break;
        case 3:
            if (read_cycle(cpu, (uint8_t)(cpu->addr + 1U), M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->base = (uint16_t)(cpu->base | ((uint16_t)value << 8));
                cpu->addr = (uint16_t)(cpu->base + cpu->regs.y);
                cpu->step = 4;
            }
            break;
        default:
            return tick_indexed_access(cpu, cycle_out, 4);
    }
    return M6502_TICK_PROGRESS;
}

/* The instructions with no operand, other than the stack and interrupt ones. */
static void execute_implied(m6502_t* cpu) {
    m6502_registers_t* regs = &cpu->regs;

    switch (m6502_get_opcode_info(cpu->opcode)->op) {
        case M6502_OP_TAX:
            set_nz(cpu, regs->x = regs->a);
            break;
        case M6502_OP_TAY:
            set_nz(cpu, regs->y = regs->a);
            break;
        case M6502_OP_TXA:
            set_nz(cpu, regs->a = regs->x);
            break;
        case M6502_OP_TYA:
            set_nz(cpu, regs->a = regs->y);
            break;
        case M6502_OP_TSX:
            set_nz(cpu, regs->x = regs->sp);
            break;
        case M6502_OP_TXS:
            regs->sp = regs->x; /* The one transfer that leaves the flags alone. */
            break;
        case M6502_OP_INX:
            set_nz(cpu, ++regs->x);
            break;
        case M6502_OP_INY:
            set_nz(cpu, ++regs->y);
            break;
        case M6502_OP_DEX:
            set_nz(cpu, --regs->x);
            break;
        case M6502_OP_DEY:
            set_nz(cpu, --regs->y);
            break;
        case M6502_OP_CLC:
            regs->p &= 0xFEU;
            break;
        case M6502_OP_SEC:
            regs->p |= 0x01U;
            break;
        case M6502_OP_CLI:
            regs->p &= 0xFBU;
            break;
        case M6502_OP_SEI:
            regs->p |= 0x04U;
            break;
        case M6502_OP_CLD:
            regs->p &= 0xF7U;
            break;
        case M6502_OP_SED:
            regs->p |= 0x08U;
            break;
        case M6502_OP_CLV:
            regs->p &= 0xBFU;
            break;
        default:
            break; /* NOP */
    }
}

/*
 * An implied or accumulator instruction has no operand, but the NMOS part still reads the byte
 * after the opcode and discards it, leaving PC there so that the same byte is fetched next.
 */
static m6502_tick_result_t tick_implied(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t discarded;

    if (!read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out, &discarded)) {
        return M6502_TICK_PROGRESS;
    }
    if (m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ACCUMULATOR) {
        cpu->regs.a = execute_modify(cpu, cpu->regs.a);
    } else {
        execute_implied(cpu);
    }
    cpu->step = 0;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/* Each branch tests one flag, for set or for clear. */
static bool branch_taken(const m6502_t* cpu) {
    switch (m6502_get_opcode_info(cpu->opcode)->op) {
        case M6502_OP_BPL:
            return (cpu->regs.p & 0x80U) == 0;
        case M6502_OP_BMI:
            return (cpu->regs.p & 0x80U) != 0;
        case M6502_OP_BVC:
            return (cpu->regs.p & 0x40U) == 0;
        case M6502_OP_BVS:
            return (cpu->regs.p & 0x40U) != 0;
        case M6502_OP_BCC:
            return (cpu->regs.p & 0x01U) == 0;
        case M6502_OP_BCS:
            return (cpu->regs.p & 0x01U) != 0;
        case M6502_OP_BNE:
            return (cpu->regs.p & 0x02U) == 0;
        default:
            return (cpu->regs.p & 0x02U) != 0; /* BEQ */
    }
}

/*
 * Cycle 2 fetches the offset and ends a branch not taken. A taken branch spends cycle 3 reading
 * the next instruction byte while it adds the offset. The offset goes into PC's low byte first, so
 * a target in another page takes a fourth cycle: a read from the wrong page while PCH is fixed.
 */
static m6502_tick_result_t tick_branch(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;
    uint16_t target;

    if (cpu->step == 3) {
        if (!read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out, &value)) {
            /* Going forward, PC's high byte is fixed even while RDY holds; going back, not. */
            if (cpu->data < 0x80U) {
                cpu->regs.pc = cpu->addr;
            }
            return M6502_TICK_PROGRESS;
        }
        /* Crossing a page polls again, and either poll is enough. */
        cpu->irq_seen = cpu->irq_seen || cpu->irq_due;
        cpu->nmi_seen = cpu->nmi_seen || cpu->nmi_due;
        cpu->regs.pc = cpu->addr;
        cpu->step = 0;
        return M6502_TICK_INSTRUCTION_COMPLETE;
    }

    if (cpu->step == 1) {
        if (!fetch_operand(cpu, cycle_out, &value)) {
            return M6502_TICK_PROGRESS;
        }
        if (!branch_taken(cpu)) {
            cpu->step = 0;
            return M6502_TICK_INSTRUCTION_COMPLETE;
        }
        cpu->data = value;
        cpu->step = 2;
        return M6502_TICK_PROGRESS;
    }

    if (!read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    /*
     * A taken branch that stays in its page acts on the sample from its first cycle, ignoring what
     * arrived during the operand fetch.
     */
    cpu->irq_seen = cpu->irq_due;
    cpu->nmi_seen = cpu->nmi_due;
    /* The offset is signed and counts from the instruction after the branch. */
    target = (uint16_t)(cpu->regs.pc + cpu->data - (cpu->data >= 0x80U ? 0x100 : 0));
    if ((target & 0xFF00U) != (cpu->regs.pc & 0xFF00U)) {
        cpu->addr = target;
        cpu->regs.pc = (uint16_t)((cpu->regs.pc & 0xFF00U) | (target & 0x00FFU));
        cpu->step = 3;
        return M6502_TICK_PROGRESS;
    }
    cpu->regs.pc = target;
    cpu->step = 0;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/* Push writes at SP and then moves it down. RDY cannot stall it, so there is nothing to report. */
static void push(m6502_t* cpu, uint8_t value, m6502_cycle_info_t* cycle_out) {
    write_cycle(cpu, (uint16_t)(0x0100U | cpu->regs.sp), value, M6502_ACCESS_STACK, cycle_out);
    cpu->regs.sp = (uint8_t)(cpu->regs.sp - 1U);
}

/* Pull moves SP up and reads there. SP moves only when the read is not held. */
static bool pull(m6502_t* cpu, m6502_cycle_info_t* cycle_out, uint8_t* value) {
    const uint8_t sp = (uint8_t)(cpu->regs.sp + 1U);

    if (!read_cycle(cpu, (uint16_t)(0x0100U | sp), M6502_ACCESS_STACK, cycle_out, value)) {
        return false;
    }
    cpu->regs.sp = sp;
    return true;
}

/* The discarded reads of the stack sequences: of the next instruction byte, or of the stack. */
static bool dummy_read(m6502_t* cpu, uint16_t addr, m6502_access_kind_t access,
                       m6502_cycle_info_t* cycle_out) {
    uint8_t discarded;

    return read_cycle(cpu, addr, access, cycle_out, &discarded);
}

static bool stack_dummy_read(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    return dummy_read(cpu, (uint16_t)(0x0100U | cpu->regs.sp), M6502_ACCESS_STACK, cycle_out);
}

/* The result of a cycle that ends an instruction. */
static m6502_tick_result_t finish(m6502_t* cpu) {
    cpu->step = 0;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/* The result of any other cycle: move on only if it was not held. */
static m6502_tick_result_t advance(m6502_t* cpu, bool done) {
    if (done) {
        cpu->step = (uint8_t)(cpu->step + 1U);
    }
    return M6502_TICK_PROGRESS;
}

/* The status byte as PHP and BRK push it: B and U, which are not real flags, read as 1. */
static uint8_t pushed_status(const m6502_t* cpu) {
    return (uint8_t)(cpu->regs.p | 0x30U);
}

/* PHA and PHP: a dummy read of the next byte, then the write. */
static m6502_tick_result_t tick_push(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    if (cpu->step == 1) {
        return advance(cpu, dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out));
    }
    push(cpu,
         m6502_get_opcode_info(cpu->opcode)->op == M6502_OP_PHA ? cpu->regs.a : pushed_status(cpu),
         cycle_out);
    return finish(cpu);
}

/* PLA and PLP: dummy reads of the next byte and of the stack while SP moves, then the pull. */
static m6502_tick_result_t tick_pull(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step == 1) {
        return advance(cpu, dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out));
    }
    if (cpu->step == 2) {
        return advance(cpu, stack_dummy_read(cpu, cycle_out));
    }
    if (!pull(cpu, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    if (m6502_get_opcode_info(cpu->opcode)->op == M6502_OP_PLA) {
        cpu->regs.a = value;
        set_nz(cpu, value);
    } else {
        cpu->regs.p = normalized_status(value);
    }
    return finish(cpu);
}

/*
 * JMP absolute ends with the second address byte. JMP indirect uses that address as a pointer, and
 * the NMOS part does not carry into the pointer's high byte: ($10FF) reads $10FF and $1000.
 */
static m6502_tick_result_t tick_jump(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case 1:
            if (fetch_operand(cpu, cycle_out, &value)) {
                cpu->addr = value;
                cpu->step = 2;
            }
            break;
        case 2:
            if (!fetch_operand(cpu, cycle_out, &value)) {
                break;
            }
            cpu->addr = (uint16_t)(cpu->addr | ((uint16_t)value << 8));
            if (m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ABSOLUTE) {
                cpu->regs.pc = cpu->addr;
                return finish(cpu);
            }
            cpu->step = 3;
            break;
        case 3:
            if (read_cycle(cpu, cpu->addr, M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->data = value;
                cpu->step = 4;
            }
            break;
        default: {
            const uint16_t high = (uint16_t)((cpu->addr & 0xFF00U) | ((cpu->addr + 1U) & 0x00FFU));

            if (!read_cycle(cpu, high, M6502_ACCESS_DATA, cycle_out, &value)) {
                break;
            }
            cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->data);
            return finish(cpu);
        }
    }
    return M6502_TICK_PROGRESS;
}

/*
 * JSR fetches the target's high byte only after pushing PC, so the pushed address is that of the
 * JSR's last byte. RTS adds the one back.
 */
static m6502_tick_result_t tick_jsr(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case 1:
            if (fetch_operand(cpu, cycle_out, &value)) {
                cpu->data = value;
                cpu->step = 2;
            }
            break;
        case 2:
            return advance(cpu, stack_dummy_read(cpu, cycle_out));
        case 3:
            push(cpu, (uint8_t)(cpu->regs.pc >> 8), cycle_out);
            cpu->step = 4;
            break;
        case 4:
            push(cpu, (uint8_t)cpu->regs.pc, cycle_out);
            cpu->step = 5;
            break;
        default:
            if (!fetch_operand(cpu, cycle_out, &value)) {
                break;
            }
            cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->data);
            return finish(cpu);
    }
    return M6502_TICK_PROGRESS;
}

/*
 * RTS and RTI start like a pull. RTI then pulls P and PC. RTS pulls PC, reads the byte there and
 * steps past it.
 */
static m6502_tick_result_t tick_return(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    const bool rti = m6502_get_opcode_info(cpu->opcode)->op == M6502_OP_RTI;
    uint8_t value;

    switch (cpu->step) {
        case 1:
            return advance(cpu, dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out));
        case 2:
            return advance(cpu, stack_dummy_read(cpu, cycle_out));
        case 3:
            if (pull(cpu, cycle_out, &value)) {
                if (rti) {
                    cpu->regs.p = normalized_status(value);
                } else {
                    cpu->data = value;
                }
                cpu->step = 4;
            }
            break;
        case 4:
            if (pull(cpu, cycle_out, &value)) {
                if (rti) {
                    cpu->data = value;
                } else {
                    cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->data);
                }
                cpu->step = 5;
            }
            break;
        default:
            if (rti) {
                if (!pull(cpu, cycle_out, &value)) {
                    break;
                }
                cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->data);
            } else {
                if (!dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
                    break;
                }
                cpu->regs.pc = (uint16_t)(cpu->regs.pc + 1U);
            }
            return finish(cpu);
    }
    return M6502_TICK_PROGRESS;
}

static void drop_nmi(m6502_t* cpu) {
    cpu->nmi_pending = false;
    cpu->nmi_seen = false;
}

/*
 * BRK skips the byte after it, pushes PC and then P with B set, and jumps through $FFFE with I set.
 * D is left alone. IRQ and NMI entry are the same sequence without the skip and with B clear. An
 * NMI latched by the time P is pushed takes over any of the three: they then jump through $FFFA.
 */
static m6502_tick_result_t tick_brk(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case 1:
            if (dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
                if (!cpu->interrupting) {
                    cpu->regs.pc = (uint16_t)(cpu->regs.pc + 1U);
                }
                cpu->step = 2;
            }
            break;
        case 2:
            push(cpu, (uint8_t)(cpu->regs.pc >> 8), cycle_out);
            cpu->step = 3;
            break;
        case 3:
            push(cpu, (uint8_t)cpu->regs.pc, cycle_out);
            cpu->step = 4;
            break;
        case 4:
            push(cpu, cpu->interrupting ? normalized_status(cpu->regs.p) : pushed_status(cpu),
                 cycle_out);
            /* Only an NMI that had arrived before this cycle is in time. */
            cpu->addr = cpu->nmi_seen ? UINT16_C(0xFFFA) : UINT16_C(0xFFFE);
            if (cpu->nmi_seen) {
                drop_nmi(cpu);
            }
            cpu->step = 5;
            break;
        case 5:
            if (read_cycle(cpu, cpu->addr, M6502_ACCESS_VECTOR, cycle_out, &value)) {
                cpu->data = value;
                cpu->regs.p |= 0x04U;
                cpu->step = 6;
                /* A sequence going through $FFFA swallows edges up to this cycle. */
                if (cpu->addr == UINT16_C(0xFFFA)) {
                    drop_nmi(cpu);
                }
            }
            break;
        default:
            /*
             * An NMI edge too late for the vector counts only if the line is still asserted in the
             * first cycle here.
             */
            if (cpu->addr == UINT16_C(0xFFFE) && !cpu->held && !cpu->nmi) {
                drop_nmi(cpu);
            }
            if (!read_cycle(cpu, (uint16_t)(cpu->addr + 1U), M6502_ACCESS_VECTOR, cycle_out,
                            &value)) {
                break;
            }
            cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->data);
            cpu->step = 0;
            if (cpu->interrupting) {
                cpu->interrupting = false;
                return M6502_TICK_INTERRUPT_COMPLETE;
            }
            return M6502_TICK_INSTRUCTION_COMPLETE;
    }
    return M6502_TICK_PROGRESS;
}

/*
 * Samples the interrupt inputs at the end of a cycle. The next fetch acts on the sample from the
 * second-to-last cycle of an instruction, taken with I as it was then, which is why CLI, SEI and PLP
 * take effect one instruction late and RTI at once.
 */
static void poll_interrupts(m6502_t* cpu) {
    bool masked = (cpu->regs.p & 0x04U) != 0;

    if (!cpu->held) {
        cpu->irq_due = cpu->irq_seen;
        cpu->nmi_due = cpu->nmi_seen;
    } else if (cpu->step == 1 && cpu->opcode == 0x58) {
        /* CLI and SEI have nothing to wait for in cycle 2, so I changes while they are held. */
        masked = false;
    } else if (cpu->step == 1 && cpu->opcode == 0x78) {
        cpu->nmi_seen = cpu->nmi_pending;
        return;
    }
    /* A held cycle can add to what was seen but does not take it back. */
    cpu->irq_seen = (cpu->held && cpu->irq_seen) || (cpu->irq && !masked);
    cpu->nmi_seen = (cpu->held && cpu->nmi_seen) || cpu->nmi_pending;
    /*
     * NMI is not seen in cycles 5 and 6 of BRK, IRQ and NMI, so the handler's first instruction
     * runs. A held cycle 7 is seen again.
     */
    if (cpu->opcode == 0x00 && (cpu->step == 5 || (cpu->step == 6 && !cpu->held))) {
        cpu->nmi_seen = false;
    }
}

static m6502_error_t run_cycle(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                               m6502_tick_result_t* result_out) {
    if (cpu->reset_pending) {
        if (cpu->step > 6) {
            return M6502_ERROR_INVALID_STATE;
        }
        *result_out = tick_reset(cpu, cycle_out);
        return M6502_OK;
    }

    if (cpu->jammed) {
        *result_out = tick_jam(cpu, cycle_out);
        return M6502_OK;
    }

    if (cpu->step == 0) {
        *result_out = tick_fetch(cpu, cycle_out);
        return M6502_OK;
    }

    const m6502_opcode_info_t* info = m6502_get_opcode_info(cpu->opcode);

    /*
     * The stack and control-flow operations have sequences of their own; every other operation
     * follows from its addressing mode.
     */
    switch (info->op) {
        case M6502_OP_BRK:
            *result_out = tick_brk(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_JSR:
            *result_out = tick_jsr(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_RTI:
        case M6502_OP_RTS:
            *result_out = tick_return(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_JMP:
            *result_out = tick_jump(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_PHA:
        case M6502_OP_PHP:
            *result_out = tick_push(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_PLA:
        case M6502_OP_PLP:
            *result_out = tick_pull(cpu, cycle_out);
            return M6502_OK;
        default:
            break;
    }
    switch (info->mode) {
        case M6502_ADDRESSING_IMPLIED:
        case M6502_ADDRESSING_ACCUMULATOR:
            *result_out = tick_implied(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_IMMEDIATE:
            *result_out = tick_immediate(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ZERO_PAGE:
            *result_out = tick_zeropage(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_X:
        case M6502_ADDRESSING_ZERO_PAGE_Y:
            *result_out = tick_zeropage_indexed(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ABSOLUTE:
            *result_out = tick_absolute(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ABSOLUTE_X:
        case M6502_ADDRESSING_ABSOLUTE_Y:
            *result_out = tick_absolute_indexed(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_INDEXED_INDIRECT:
            *result_out = tick_indexed_indirect(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_INDIRECT_INDEXED:
            *result_out = tick_indirect_indexed(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_RELATIVE:
            *result_out = tick_branch(cpu, cycle_out);
            break;
        default:
            return M6502_ERROR_INVALID_STATE; /* INDIRECT is JMP only */
    }
    return M6502_OK;
}

/*
 * Sets V for an SO edge, after the cycle's own work, so the next cycle is the first to see it. An
 * instruction that writes V wins over an edge in the cycle of its write, and ADC, SBC and CLV also
 * over one in the first cycle of the next opcode fetch. CLV goes on winning while RDY holds that
 * fetch, up to and including the cycle that completes it. Measured on the perfect6502 netlist.
 */
static void apply_so(m6502_t* cpu) {
    const m6502_operation_t op = m6502_get_opcode_info(cpu->opcode)->op;
    const bool done = !cpu->held && cpu->step == 0;
    const bool arithmetic =
        done && (op == M6502_OP_ADC || op == M6502_OP_SBC || op == M6502_OP_CLV ||
                 op == M6502_OP_RRA || op == M6502_OP_ISC ||
                 op == M6502_OP_USBC || op == M6502_OP_ARR);
    const bool wrote = arithmetic || (done && (op == M6502_OP_BIT || op == M6502_OP_PLP)) ||
                       (!cpu->held && cpu->step == 4 && op == M6502_OP_RTI);

    if (cpu->so_edge && !wrote && !cpu->so_blocked) {
        cpu->regs.p |= 0x40U;
    }
    cpu->so_edge = false;
    cpu->so_blocked = arithmetic || (cpu->so_blocked && cpu->held && op == M6502_OP_CLV);
}

m6502_error_t m6502_tick(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                         m6502_tick_result_t* result_out) {
    m6502_error_t error = validate_call(cpu, result_out);

    if (error != M6502_OK) {
        return error;
    }
    error = run_cycle(cpu, cycle_out, result_out);
    if (error != M6502_OK) {
        return error;
    }
    apply_so(cpu);
    if (cpu->reset_pending) {
        return M6502_OK;
    }
    poll_interrupts(cpu);
    return M6502_OK;
}

m6502_error_t m6502_step_instruction(m6502_t* cpu, m6502_step_result_t* result_out) {
    m6502_step_result_t result = { 0 };
    m6502_tick_result_t tick = M6502_TICK_PROGRESS;
    m6502_error_t error = validate_call(cpu, result_out);

    if (error != M6502_OK) {
        return error;
    }

    /* A jammed CPU never reaches another boundary, so report it without clocking the bus. */
    if (cpu->jammed) {
        tick = M6502_TICK_JAMMED;
    }
    while (tick == M6502_TICK_PROGRESS) {
        error = m6502_tick(cpu, NULL, &tick);
        if (error != M6502_OK) {
            return error;
        }
        ++result.cycles;
    }

    if (tick == M6502_TICK_JAMMED) {
        result.outcome = M6502_STEP_JAMMED;
    } else if (tick == M6502_TICK_RESET_COMPLETE || tick == M6502_TICK_INTERRUPT_COMPLETE) {
        result.outcome = M6502_STEP_INTERRUPT_COMPLETE;
    } else {
        result.outcome = M6502_STEP_INSTRUCTION_COMPLETE;
    }
    *result_out = result;
    return M6502_OK;
}

m6502_error_t m6502_run(m6502_t* cpu, uint64_t budget, uint64_t* cycles_out) {
    m6502_tick_result_t tick;
    uint64_t i;
    /* Checked here too: a zero budget never reaches m6502_tick. */
    m6502_error_t error = validate_call(cpu, cycles_out);

    if (error != M6502_OK) {
        return error;
    }

    for (i = 0; i < budget; ++i) {
        error = m6502_tick(cpu, NULL, &tick);
        if (error != M6502_OK) {
            return error;
        }
    }
    *cycles_out = budget;
    return M6502_OK;
}

m6502_error_t m6502_set_irq_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    cpu->irq = asserted;
    return M6502_OK;
}

m6502_error_t m6502_set_nmi_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    /* NMI is edge-triggered. An edge before reset's seventh cycle is dropped (SPECS 11.2). */
    if (asserted && !cpu->nmi && !(cpu->reset_pending && cpu->step < 6)) {
        cpu->nmi_pending = true;
    }
    cpu->nmi = asserted;
    return M6502_OK;
}

m6502_error_t m6502_set_rdy_line(m6502_t* cpu, bool ready) {
    m6502_error_t error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    cpu->rdy = ready;
    return M6502_OK;
}

m6502_error_t m6502_set_so_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    /* Asserted is the low level of the pin, so becoming asserted is its falling edge. */
    if (asserted && !cpu->so) {
        cpu->so_edge = true;
    }
    cpu->so = asserted;
    return M6502_OK;
}

m6502_error_t m6502_get_snapshot(const m6502_t* cpu, m6502_snapshot_t* out) {
    m6502_error_t error = validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }
    *out = (m6502_snapshot_t){
        .regs = cpu->regs,
        .cycles = cpu->cycles,
        .addr = cpu->addr,
        .base = cpu->base,
        .opcode = cpu->opcode,
        .step = cpu->step,
        .data = cpu->data,
        .jammed = cpu->jammed,
        .high_fixed = cpu->high_fixed,
        .mask_lost = cpu->mask_lost,
        .held = cpu->held,
        .so_edge = cpu->so_edge,
        .so_blocked = cpu->so_blocked,
        .interrupting = cpu->interrupting,
        .irq_seen = cpu->irq_seen,
        .irq_due = cpu->irq_due,
        .nmi_seen = cpu->nmi_seen,
        .nmi_due = cpu->nmi_due,
        .reset_pending = cpu->reset_pending,
        .irq = cpu->irq,
        .nmi = cpu->nmi,
        .nmi_pending = cpu->nmi_pending,
        .rdy = cpu->rdy,
        .so = cpu->so,
    };
    return M6502_OK;
}

/*
 * What a CPU can be in: a step its sequence has (reset 0-6, a jam 1-5, otherwise below the
 * opcode's longest run), status with U set and B clear, and no jam while resetting. The rest are
 * free: addresses, data and the flags can be anything.
 */
m6502_error_t m6502_check_snapshot(const m6502_snapshot_t* snapshot) {
    const m6502_opcode_info_t* info;
    bool step_exists;

    if (snapshot == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    info = m6502_get_opcode_info(snapshot->opcode);
    if (snapshot->reset_pending) {
        step_exists = !snapshot->jammed && snapshot->step <= 6;
    } else if (snapshot->jammed) {
        step_exists = info->op == M6502_OP_KIL && snapshot->step >= 1 && snapshot->step <= 5;
    } else {
        step_exists = snapshot->step < info->max_cycles;
    }
    if (!step_exists || snapshot->regs.p != normalized_status(snapshot->regs.p) ||
        (snapshot->interrupting && snapshot->opcode != 0x00)) {
        return M6502_ERROR_INVALID_SNAPSHOT;
    }
    return M6502_OK;
}

m6502_error_t m6502_set_snapshot(m6502_t* cpu, const m6502_snapshot_t* snapshot) {
    m6502_error_t error = validate_call(cpu, snapshot);

    if (error != M6502_OK) {
        return error;
    }
    error = m6502_check_snapshot(snapshot);
    if (error != M6502_OK) {
        return error;
    }
    cpu->regs = snapshot->regs;
    cpu->cycles = snapshot->cycles;
    cpu->addr = snapshot->addr;
    cpu->base = snapshot->base;
    cpu->opcode = snapshot->opcode;
    cpu->step = snapshot->step;
    cpu->data = snapshot->data;
    cpu->jammed = snapshot->jammed;
    cpu->high_fixed = snapshot->high_fixed;
    cpu->mask_lost = snapshot->mask_lost;
    cpu->held = snapshot->held;
    cpu->so_edge = snapshot->so_edge;
    cpu->so_blocked = snapshot->so_blocked;
    cpu->interrupting = snapshot->interrupting;
    cpu->irq_seen = snapshot->irq_seen;
    cpu->irq_due = snapshot->irq_due;
    cpu->nmi_seen = snapshot->nmi_seen;
    cpu->nmi_due = snapshot->nmi_due;
    cpu->reset_pending = snapshot->reset_pending;
    cpu->irq = snapshot->irq;
    cpu->nmi = snapshot->nmi;
    cpu->nmi_pending = snapshot->nmi_pending;
    cpu->rdy = snapshot->rdy;
    cpu->so = snapshot->so;
    return M6502_OK;
}

m6502_error_t m6502_get_registers(const m6502_t* cpu, m6502_registers_t* out) {
    m6502_error_t error = validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->regs;
    out->p = normalized_status(out->p);
    return M6502_OK;
}

m6502_error_t m6502_get_status(const m6502_t* cpu, uint8_t* out) {
    m6502_error_t error = validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = normalized_status(cpu->regs.p);
    return M6502_OK;
}

m6502_error_t m6502_get_cycle_count(const m6502_t* cpu, uint64_t* out) {
    m6502_error_t error = validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->cycles;
    return M6502_OK;
}

m6502_error_t m6502_is_jammed(const m6502_t* cpu, bool* out) {
    m6502_error_t error = validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->jammed;
    return M6502_OK;
}

/* ---- Diagnostics: disassembly and trace text ---- */

/* Copies a finished line into the caller's buffer, or leaves the buffer alone if it is too small. */
static m6502_error_t copy_text(const char* text, char* out, size_t size) {
    const size_t length = strlen(text);

    if (length >= size) {
        return M6502_ERROR_BUFFER_TOO_SMALL;
    }
    memcpy(out, text, length + 1);
    return M6502_OK;
}

m6502_error_t m6502_disassemble(const m6502_t* cpu, uint16_t address, char* out, size_t size,
                                uint8_t* length_out) {
    /* In the order of m6502_operation_t. */
    static const char names[][5] = {
        "ADC", "AND", "ASL", "BCC", "BCS", "BEQ", "BIT", "BMI", "BNE", "BPL", "BRK",  "BVC",
        "BVS", "CLC", "CLD", "CLI", "CLV", "CMP", "CPX", "CPY", "DEC", "DEX", "DEY",  "EOR",
        "INC", "INX", "INY", "JMP", "JSR", "LDA", "LDX", "LDY", "LSR", "NOP", "ORA",  "PHA",
        "PHP", "PLA", "PLP", "ROL", "ROR", "RTI", "RTS", "SBC", "SEC", "SED", "SEI",  "STA",
        "STX", "STY", "TAX", "TAY", "TSX", "TXA", "TXS", "TYA", "SLO", "RLA", "SRE",  "RRA",
        "SAX", "LAX", "DCP", "ISC", "ANC", "ALR", "ARR", "XAA", "AXS", "LXA", "USBC", "LAS",
        "AHX", "TAS", "SHX", "SHY", "KIL"
    };
    char operand[10] = "";
    char text[M6502_DISASSEMBLY_SIZE];
    const m6502_opcode_info_t* info;
    uint8_t low = 0;
    unsigned word = 0;
    m6502_error_t error;

    if (out == NULL || length_out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    if (cpu->bus.peek == NULL) {
        return M6502_ERROR_NO_PEEK;
    }

    info = m6502_get_opcode_info(cpu->bus.peek(cpu->bus.context, address));
    if (info->length > 1) {
        low = cpu->bus.peek(cpu->bus.context, (uint16_t)(address + 1U));
        word = low;
    }
    if (info->length > 2) {
        word |= (unsigned)cpu->bus.peek(cpu->bus.context, (uint16_t)(address + 2U)) << 8;
    }

    switch (info->mode) {
        case M6502_ADDRESSING_IMPLIED:
            break;
        case M6502_ADDRESSING_ACCUMULATOR:
            (void)snprintf(operand, sizeof operand, " A");
            break;
        case M6502_ADDRESSING_IMMEDIATE:
            (void)snprintf(operand, sizeof operand, " #$%02X", word);
            break;
        case M6502_ADDRESSING_ZERO_PAGE:
            (void)snprintf(operand, sizeof operand, " $%02X", word);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_X:
            (void)snprintf(operand, sizeof operand, " $%02X,X", word);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_Y:
            (void)snprintf(operand, sizeof operand, " $%02X,Y", word);
            break;
        case M6502_ADDRESSING_ABSOLUTE:
            (void)snprintf(operand, sizeof operand, " $%04X", word);
            break;
        case M6502_ADDRESSING_ABSOLUTE_X:
            (void)snprintf(operand, sizeof operand, " $%04X,X", word);
            break;
        case M6502_ADDRESSING_ABSOLUTE_Y:
            (void)snprintf(operand, sizeof operand, " $%04X,Y", word);
            break;
        case M6502_ADDRESSING_RELATIVE:
            /* The target, not the offset: the offset counts from the next instruction. */
            word = (uint16_t)(address + 2U + low - (low >= 0x80U ? 0x100U : 0U));
            (void)snprintf(operand, sizeof operand, " $%04X", word);
            break;
        case M6502_ADDRESSING_INDIRECT:
            (void)snprintf(operand, sizeof operand, " ($%04X)", word);
            break;
        case M6502_ADDRESSING_INDEXED_INDIRECT:
            (void)snprintf(operand, sizeof operand, " ($%02X,X)", word);
            break;
        case M6502_ADDRESSING_INDIRECT_INDEXED:
            (void)snprintf(operand, sizeof operand, " ($%02X),Y", word);
            break;
    }

    (void)snprintf(text, sizeof text, "%s%s%s%s", info->undocumented ? "*" : "", names[info->op],
                   operand,
                   info->op == M6502_OP_KIL ? " ; JAM"
                   : info->unstable         ? " ; unstable"
                                            : "");
    error = copy_text(text, out, size);
    if (error == M6502_OK) {
        *length_out = info->length;
    }
    return error;
}

m6502_error_t m6502_get_trace(const m6502_t* cpu, const m6502_cycle_info_t* cycle,
                              m6502_trace_t* out) {
    m6502_error_t error = cycle == NULL ? M6502_ERROR_NULL_ARGUMENT : validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }
    *out = (m6502_trace_t){
        .cycle = *cycle, .regs = cpu->regs, .opcode = cpu->opcode, .step = cpu->step
    };
    out->regs.p = normalized_status(out->regs.p);
    return M6502_OK;
}

m6502_error_t m6502_format_trace(const m6502_trace_t* trace, char* out, size_t size) {
    static const char* const kinds[] = { "OPCODE", "OPERAND", "DATA", "DUMMY",
                                         "STACK",  "VECTOR",  "JAM" };
    const m6502_cycle_info_t* cycle;
    char text[M6502_TRACE_SIZE];

    if (trace == NULL || out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    cycle = &trace->cycle;
    (void)snprintf(
        text, sizeof text,
        "%llu %c $%04X $%02X %-7s PC=%04X A=%02X X=%02X Y=%02X SP=%02X P=%02X OP=%02X STEP=%u%s%s",
        (unsigned long long)cycle->cycle, cycle->rw == M6502_BUS_WRITE ? 'W' : 'R',
        (unsigned)cycle->addr, (unsigned)cycle->data,
        (unsigned)cycle->access < sizeof kinds / sizeof kinds[0] ? kinds[cycle->access] : "?",
        (unsigned)trace->regs.pc, (unsigned)trace->regs.a, (unsigned)trace->regs.x,
        (unsigned)trace->regs.y, (unsigned)trace->regs.sp, (unsigned)trace->regs.p,
        (unsigned)trace->opcode, (unsigned)trace->step, cycle->sync ? " SYNC" : "",
        cycle->held ? " HELD" : "");
    return copy_text(text, out, size);
}
