#include <stddef.h>
#include <m6502.h>

static m6502_error_t validate_cpu(const m6502_t* cpu) {
    if (cpu == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    if (!cpu->initialized) {
        return M6502_ERROR_NOT_INITIALIZED;
    }
    return M6502_OK;
}

static uint8_t normalized_status(uint8_t status) {
    return (uint8_t)((status | UINT8_C(0x20)) & (uint8_t)~UINT8_C(0x10));
}

static uint8_t read_cycle(m6502_t* cpu, uint16_t addr, m6502_access_kind_t access, bool held,
                          m6502_cycle_info_t* cycle) {
    uint8_t data = cpu->bus.read(cpu->bus.context, addr, access);

    cpu->cycles += UINT64_C(1);
    cycle->cycle = cpu->cycles;
    cycle->addr = addr;
    cycle->data = data;
    cycle->rw = M6502_BUS_READ;
    cycle->access = access;
    cycle->sync = access == M6502_ACCESS_OPCODE_FETCH;
    cycle->held = held;
    return data;
}

static m6502_error_t tick_reset(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                                m6502_tick_result_t* result_out) {
    m6502_cycle_info_t cycle;
    m6502_access_kind_t access;
    uint16_t addr;
    uint8_t data;
    uint8_t step = cpu->step;
    bool held = !cpu->rdy;

    if (step > 6) {
        return M6502_ERROR_INVALID_STATE;
    }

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

    if (step == 0) {
        cpu->regs.p = normalized_status((uint8_t)(cpu->regs.p | UINT8_C(0x04)));
    }

    data = read_cycle(cpu, addr, access, held, &cycle);
    if (cycle_out != NULL) {
        *cycle_out = cycle;
    }
    if (held) {
        *result_out = M6502_TICK_PROGRESS;
        return M6502_OK;
    }

    if (step >= 2 && step < 5) {
        cpu->regs.sp = (uint8_t)(cpu->regs.sp - UINT8_C(1));
    } else if (step == 5) {
        cpu->addr = data;
    } else if (step == 6) {
        cpu->regs.pc = (uint16_t)(((uint16_t)data << 8) | cpu->addr);
        cpu->reset_pending = false;
        cpu->step = 0;
        *result_out = M6502_TICK_RESET_COMPLETE;
        return M6502_OK;
    }

    cpu->step = (uint8_t)(step + 1U);
    *result_out = M6502_TICK_PROGRESS;
    return M6502_OK;
}

m6502_error_t m6502_init(m6502_t* cpu, const m6502_bus_t* bus, const m6502_config_t* config) {
    m6502_bus_t bus_copy;
    uint8_t unstable_magic;

    if (cpu == NULL || bus == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    if (bus->read == NULL || bus->write == NULL) {
        return M6502_ERROR_INVALID_BUS;
    }

    bus_copy = *bus;
    unstable_magic = config == NULL ? M6502_DEFAULT_UNSTABLE_MAGIC : config->unstable_magic;

    cpu->bus = bus_copy;
    cpu->config.unstable_magic = unstable_magic;
    cpu->regs.a = 0;
    cpu->regs.x = 0;
    cpu->regs.y = 0;
    cpu->regs.sp = 0;
    cpu->regs.pc = 0;
    cpu->regs.p = UINT8_C(0x24);
    cpu->cycles = 0;
    cpu->addr = 0;
    cpu->base = 0;
    cpu->opcode = 0;
    cpu->step = 0;
    cpu->operand = 0;
    cpu->data = 0;
    cpu->jammed = false;
    cpu->reset_pending = false;
    cpu->irq = false;
    cpu->nmi = false;
    cpu->nmi_pending = false;
    cpu->rdy = true;
    cpu->so = false;
    cpu->initialized = true;
    return M6502_OK;
}

m6502_error_t m6502_reset(m6502_t* cpu) {
    m6502_error_t error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    cpu->jammed = false;
    cpu->reset_pending = true;
    cpu->nmi_pending = false;
    cpu->addr = 0;
    cpu->base = 0;
    cpu->opcode = 0;
    cpu->step = 0;
    cpu->operand = 0;
    cpu->data = 0;
    return M6502_OK;
}

m6502_error_t m6502_tick(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                         m6502_tick_result_t* result_out) {
    m6502_error_t error;
    m6502_cycle_info_t cycle;
    uint8_t opcode;
    bool held;

    if (result_out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    if (cpu->reset_pending) {
        return tick_reset(cpu, cycle_out, result_out);
    }

    held = !cpu->rdy;
    opcode = read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_OPCODE_FETCH, held, &cycle);
    if (!held) {
        cpu->opcode = opcode;
        cpu->regs.pc = (uint16_t)(cpu->regs.pc + UINT16_C(1));
    }
    if (cycle_out != NULL) {
        *cycle_out = cycle;
    }
    *result_out = M6502_TICK_PROGRESS;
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

    if (asserted && !cpu->nmi && !cpu->reset_pending) {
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
    cpu->so = asserted;
    return M6502_OK;
}

m6502_error_t m6502_get_registers(const m6502_t* cpu, m6502_registers_t* out) {
    m6502_error_t error;
    m6502_registers_t registers;

    if (out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    registers = cpu->regs;
    registers.p = normalized_status(registers.p);
    *out = registers;
    return M6502_OK;
}

m6502_error_t m6502_get_status(const m6502_t* cpu, uint8_t* out) {
    m6502_error_t error;
    uint8_t status;

    if (out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    status = normalized_status(cpu->regs.p);
    *out = status;
    return M6502_OK;
}

m6502_error_t m6502_get_cycle_count(const m6502_t* cpu, uint64_t* out) {
    m6502_error_t error;

    if (out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->cycles;
    return M6502_OK;
}

m6502_error_t m6502_is_jammed(const m6502_t* cpu, bool* out) {
    m6502_error_t error;

    if (out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->jammed;
    return M6502_OK;
}
