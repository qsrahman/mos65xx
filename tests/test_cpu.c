#include <stdio.h>
#include <string.h>

#include <m6502.h>

/*
 * A second transcription of the NMOS opcode matrix, in grid form (row = high nibble, column = low
 * nibble), checked against the table in src/opcodes.c.
 *
 * Token: flag, mnemonic, mode, minimum cycles, '*' if a page-crossing indexed read costs one more.
 * Flag: '!' undocumented, '~' undocumented and unstable. Modes: none = implied, A accumulator,
 * # immediate, z zp, zx zp,X, zy zp,Y, a abs, ax abs,X, ay abs,Y, r relative, i indirect,
 * xi (zp,X), iy (zp),Y. Undocumented SBC is the $EB alias.
 */
static const char* const matrix[16] = {
    "BRK7 ORAxi6 !KIL1 !SLOxi8 !NOPz3 ORAz3 ASLz5 !SLOz5 "
    "PHP3 ORA#2 ASLA2 !ANC#2 !NOPa4 ORAa4 ASLa6 !SLOa6",
    "BPLr2 ORAiy5* !KIL1 !SLOiy8 !NOPzx4 ORAzx4 ASLzx6 !SLOzx6 "
    "CLC2 ORAay4* !NOP2 !SLOay7 !NOPax4* ORAax4* ASLax7 !SLOax7",
    "JSRa6 ANDxi6 !KIL1 !RLAxi8 BITz3 ANDz3 ROLz5 !RLAz5 "
    "PLP4 AND#2 ROLA2 !ANC#2 BITa4 ANDa4 ROLa6 !RLAa6",
    "BMIr2 ANDiy5* !KIL1 !RLAiy8 !NOPzx4 ANDzx4 ROLzx6 !RLAzx6 "
    "SEC2 ANDay4* !NOP2 !RLAay7 !NOPax4* ANDax4* ROLax7 !RLAax7",
    "RTI6 EORxi6 !KIL1 !SRExi8 !NOPz3 EORz3 LSRz5 !SREz5 "
    "PHA3 EOR#2 LSRA2 !ALR#2 JMPa3 EORa4 LSRa6 !SREa6",
    "BVCr2 EORiy5* !KIL1 !SREiy8 !NOPzx4 EORzx4 LSRzx6 !SREzx6 "
    "CLI2 EORay4* !NOP2 !SREay7 !NOPax4* EORax4* LSRax7 !SREax7",
    "RTS6 ADCxi6 !KIL1 !RRAxi8 !NOPz3 ADCz3 RORz5 !RRAz5 "
    "PLA4 ADC#2 RORA2 !ARR#2 JMPi5 ADCa4 RORa6 !RRAa6",
    "BVSr2 ADCiy5* !KIL1 !RRAiy8 !NOPzx4 ADCzx4 RORzx6 !RRAzx6 "
    "SEI2 ADCay4* !NOP2 !RRAay7 !NOPax4* ADCax4* RORax7 !RRAax7",
    "!NOP#2 STAxi6 !NOP#2 !SAXxi6 STYz3 STAz3 STXz3 !SAXz3 "
    "DEY2 !NOP#2 TXA2 ~XAA#2 STYa4 STAa4 STXa4 !SAXa4",
    "BCCr2 STAiy6 !KIL1 ~AHXiy6 STYzx4 STAzx4 STXzy4 !SAXzy4 "
    "TYA2 STAay5 TXS2 ~TASay5 ~SHYax5 STAax5 ~SHXay5 ~AHXay5",
    "LDY#2 LDAxi6 LDX#2 !LAXxi6 LDYz3 LDAz3 LDXz3 !LAXz3 "
    "TAY2 LDA#2 TAX2 ~LXA#2 LDYa4 LDAa4 LDXa4 !LAXa4",
    "BCSr2 LDAiy5* !KIL1 !LAXiy5* LDYzx4 LDAzx4 LDXzy4 !LAXzy4 "
    "CLV2 LDAay4* TSX2 ~LASay4* LDYax4* LDAax4* LDXay4* !LAXay4*",
    "CPY#2 CMPxi6 !NOP#2 !DCPxi8 CPYz3 CMPz3 DECz5 !DCPz5 "
    "INY2 CMP#2 DEX2 !AXS#2 CPYa4 CMPa4 DECa6 !DCPa6",
    "BNEr2 CMPiy5* !KIL1 !DCPiy8 !NOPzx4 CMPzx4 DECzx6 !DCPzx6 "
    "CLD2 CMPay4* !NOP2 !DCPay7 !NOPax4* CMPax4* DECax7 !DCPax7",
    "CPX#2 SBCxi6 !NOP#2 !ISCxi8 CPXz3 SBCz3 INCz5 !ISCz5 "
    "INX2 SBC#2 NOP2 !SBC#2 CPXa4 SBCa4 INCa6 !ISCa6",
    "BEQr2 SBCiy5* !KIL1 !ISCiy8 !NOPzx4 SBCzx4 INCzx6 !ISCzx6 "
    "SED2 SBCay4* !NOP2 !ISCay7 !NOPax4* SBCax4* INCax7 !ISCax7",
};

/*
 * In m6502_operation_t order, four characters each, so an offset divided by 4 is the enum value.
 * "USB" stands for USBC.
 */
static const char mnemonics[] =
    "ADC AND ASL BCC BCS BEQ BIT BMI BNE BPL BRK BVC BVS CLC CLD CLI CLV CMP CPX CPY DEC DEX "
    "DEY EOR INC INX INY JMP JSR LDA LDX LDY LSR NOP ORA PHA PHP PLA PLP ROL ROR RTI RTS SBC "
    "SEC SED SEI STA STX STY TAX TAY TSX TXA TXS TYA SLO RLA SRE RRA SAX LAX DCP ISC ANC ALR "
    "ARR XAA AXS LXA USB LAS AHX TAS SHX SHY KIL ";

static const struct {
    const char* code;
    m6502_addressing_mode_t mode;
    int length;
} modes[] = {
    { "", M6502_ADDRESSING_IMPLIED, 1 },
    { "A", M6502_ADDRESSING_ACCUMULATOR, 1 },
    { "#", M6502_ADDRESSING_IMMEDIATE, 2 },
    { "z", M6502_ADDRESSING_ZERO_PAGE, 2 },
    { "zx", M6502_ADDRESSING_ZERO_PAGE_X, 2 },
    { "zy", M6502_ADDRESSING_ZERO_PAGE_Y, 2 },
    { "a", M6502_ADDRESSING_ABSOLUTE, 3 },
    { "ax", M6502_ADDRESSING_ABSOLUTE_X, 3 },
    { "ay", M6502_ADDRESSING_ABSOLUTE_Y, 3 },
    { "r", M6502_ADDRESSING_RELATIVE, 2 },
    { "i", M6502_ADDRESSING_INDIRECT, 3 },
    { "xi", M6502_ADDRESSING_INDEXED_INDIRECT, 2 },
    { "iy", M6502_ADDRESSING_INDIRECT_INDEXED, 2 },
};

/* Compare one table entry with its matrix token. */
static bool entry_matches(const m6502_opcode_info_t* info, const char* token) {
    const bool unstable = token[0] == '~';
    const bool undocumented = unstable || token[0] == '!';
    const char* text = token + (undocumented ? 1 : 0);
    char name[5] = { 0 };
    char code[3] = { 0 };
    const char* found;
    m6502_operation_t op;
    size_t code_length;
    size_t i;
    int cycles;
    int extra;

    memcpy(name, text, 3);
    name[3] = ' ';
    found = strstr(mnemonics, name);
    if (found == NULL) {
        return false;
    }
    op = (m6502_operation_t)((found - mnemonics) / 4);
    if (undocumented && op == M6502_OP_SBC) {
        op = M6502_OP_USBC;
    }

    text += 3;
    code_length = strcspn(text, "0123456789");
    if (code_length > 2) {
        return false;
    }
    memcpy(code, text, code_length);
    cycles = text[code_length] - '0';

    for (i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        if (strcmp(code, modes[i].code) == 0) {
            break;
        }
    }
    if (i == sizeof(modes) / sizeof(modes[0])) {
        return false;
    }
    /* A taken branch costs one more cycle, and a second one across a page. */
    extra = modes[i].mode == M6502_ADDRESSING_RELATIVE ? 2 : text[code_length + 1] == '*';

    return info->op == op && info->mode == modes[i].mode && info->length == modes[i].length &&
           info->min_cycles == cycles && info->max_cycles == cycles + extra &&
           info->undocumented == undocumented && info->unstable == unstable;
}

bool test_opcode_table(void) {
    int documented = 0;
    int undocumented = 0;
    int unstable = 0;
    int jam = 0;
    int unofficial_nop = 0;
    bool passed = true;
    int opcode = 0;

    for (int row = 0; row < 16; ++row) {
        const char* cursor = matrix[row];
        for (int column = 0; column < 16; ++column, ++opcode) {
            const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);
            char token[10] = { 0 };
            int used = 0;

            if (sscanf(cursor, "%9s%n", token, &used) != 1 || info->opcode != opcode ||
                !entry_matches(info, token)) {
                fprintf(stderr, "opcode table mismatch at $%02X (%s)\n", (unsigned)opcode, token);
                passed = false;
            }
            cursor += used;

            documented += !info->undocumented;
            undocumented += info->undocumented;
            unstable += info->unstable;
            jam += info->op == M6502_OP_KIL;
            unofficial_nop += info->op == M6502_OP_NOP && info->undocumented;
        }
    }

    if (documented != 151 || undocumented != 105 || unstable != 8 || jam != 12 ||
        unofficial_nop != 27) {
        fprintf(stderr,
                "opcode counts: %d documented, %d undocumented, %d unstable, %d JAM, %d NOP\n",
                documented, undocumented, unstable, jam, unofficial_nop);
        passed = false;
    }
    return passed;
}
