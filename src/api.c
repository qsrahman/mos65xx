/*
 * The public input-line and register functions. They read or set the CPU's fields and make no bus
 * access.
 */

#include "internal.h"

/**
 * Set the state of the IRQ (Interrupt Request) line.
 * @param cpu Pointer to the CPU state.
 * @param asserted True if the line is asserted, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_irq_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    cpu->irq = asserted;
    return M6502_OK;
}

/**
 * Set the state of the NMI (Non-Maskable Interrupt) line.
 * @param cpu Pointer to the CPU state.
 * @param asserted True if the line is asserted, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_nmi_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = m6502_validate_cpu(cpu);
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

/**
 * Set the state of the RDY (Ready) line.
 * @param cpu Pointer to the CPU state.
 * @param ready True if the CPU is ready, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_rdy_line(m6502_t* cpu, bool ready) {
    m6502_error_t error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    cpu->rdy = ready;
    return M6502_OK;
}

/**
 * Set the state of the SO (Set Overflow) line.
 * @param cpu Pointer to the CPU state.
 * @param asserted True if the line is asserted, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_so_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = m6502_validate_cpu(cpu);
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

/**
 * Get the current CPU registers.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to the structure to store the registers.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_registers(const m6502_t* cpu, m6502_registers_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->regs;
    out->p = m6502_normalized_status(out->p);
    return M6502_OK;
}

/**
 * Set the registers where an instruction has ended.
 * @param cpu Pointer to the CPU state.
 * @param regs The new registers. U and B of P are normalized, as m6502_get_registers reports it.
 * @return M6502_OK on success, M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS in the middle of an
 * instruction, an interrupt entry or reset, or when jammed, or another error code.
 * @note An interrupt that was already due at the last cycle stays due, whatever I is now.
 */
m6502_error_t m6502_set_registers(m6502_t* cpu, const m6502_registers_t* regs) {
    m6502_error_t error = m6502_validate_call(cpu, regs);

    if (error != M6502_OK) {
        return error;
    }
    if (cpu->step != 0 || cpu->jammed || cpu->reset_pending) {
        return M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS;
    }

    cpu->regs = *regs;
    cpu->regs.p = m6502_normalized_status(regs->p);
    return M6502_OK;
}

/**
 * Get the current status register of the CPU.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to store the status register value.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_status(const m6502_t* cpu, uint8_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = m6502_normalized_status(cpu->regs.p);
    return M6502_OK;
}

/**
 * Get the current cycle count of the CPU.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to store the cycle count.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_cycle_count(const m6502_t* cpu, uint64_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->cycles;
    return M6502_OK;
}

/**
 * Check if the CPU is jammed.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to store the result (true if jammed, false otherwise).
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_is_jammed(const m6502_t* cpu, bool* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->jammed;
    return M6502_OK;
}
