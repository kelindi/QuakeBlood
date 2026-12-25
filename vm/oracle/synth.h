/* Makes a .qvm that tries every opcode on edge-case values, with its operands coming from every
 * place the Blood translator treats differently, plus random expression trees, live stack entries
 * across calls and branches, switches, recursion, function pointers and nested entry.
 * Every result goes out through system call 0. */
static byte sy_code[1 << 21]; static int sy_n, sy_ic, sy_id, sy_jt[256], sy_njt;
static unsigned sy_seed = 12345;
static int rnd(int n) { sy_seed = sy_seed * 1103515245 + 12345; return (sy_seed >> 8) % n; }
static int o1(int op) { sy_code[sy_n++] = op; return sy_ic++; }
static int o5(int op, int v) { sy_code[sy_n++] = op; memcpy(sy_code + sy_n, &v, 4); sy_n += 4; return sy_ic++; }
static int arg(int at) { sy_code[sy_n++] = OP_ARG; sy_code[sy_n++] = at; return sy_ic++; }
static int hole(int op) { o5(op, 0); return sy_n - 4; }			/* an operand to fill in later */
static void here(int at) { memcpy(sy_code + at, &sy_ic, 4); }
#define FRAME 256
#define SY_G 64			/* globals: one word per operand slot */
#define SY_TABLE 256		/* 64 words of data */
#define SY_OUT 1024
#define L_OUT 40
#define L_V 48			/* locals: value, value - 7, pointer to the global */
static int f_identity, f_sum, f_fact, f_bump;
static void konst(int v) { o5(OP_CONST, v); }
static void local4(int off) { o5(OP_LOCAL, off); o1(OP_LOAD4); }
static void set_local(int off, int v) { o5(OP_LOCAL, off); konst(v); o1(OP_STORE4); }
static void prepare(int slot, int v) {
	set_local(L_V + slot * 16, v); set_local(L_V + slot * 16 + 4, (int)((unsigned)v - 7u)); set_local(L_V + slot * 16 + 8, SY_G + slot * 4);
	konst(SY_G + slot * 4); konst(v); o1(OP_STORE4);
}
/* Pushes the prepared value in one of 6 ways. */
static void push(int form, int slot, int v) {
	int l = L_V + slot * 16;
	switch (form) {
	case 0: konst(v); break;
	case 1: local4(l); break;
	case 2: konst(SY_G + slot * 4); o1(OP_LOAD4); break;
	case 3: local4(l + 8); o1(OP_LOAD4); break;
	case 4: local4(l + 4); konst(7); o1(OP_ADD); break;
	case 5: konst(v); arg(8); konst(f_identity); o1(OP_CALL); break;
	}
}
static void send(void) { konst(-1); o1(OP_CALL); o1(OP_POP); }
/* Statement: report what expr() pushes, through one of 4 kinds of store. */
#define REPORT(expr) do { int way = rnd(4); \
	if (way == 0) { expr; arg(12); } \
	else if (way == 1) { o5(OP_LOCAL, L_OUT); expr; o1(OP_STORE4); local4(L_OUT); arg(12); } \
	else if (way == 2) { konst(SY_OUT); expr; o1(OP_STORE4); konst(SY_OUT); o1(OP_LOAD4); arg(12); } \
	else { local4(L_V + 12); expr; o1(OP_STORE4); konst(SY_OUT + 4); o1(OP_LOAD4); arg(12); } \
	konst(sy_id++); arg(8); send(); } while (0)
static const int ints[] = { 0, 1, -1, 2, 7, 31, 32, 33, 0x7fffffff, (int)0x80000000, 0xff, 0x80, 0x8000, 12345, -12345 };
static const float floats[] = { 0.0f, -0.0f, 1, -1, 0.5f, 1.5f, 2.5f, -2.5f, -0.5f, 0.49999997f, 8388607.5f, 1e10f, -3e9f, 2147483648.0f, 1e38f, 1e-40f, 123.456f, INFINITY, -INFINITY, NAN };
static const float tame[] = { 1, -1, 0.5f, 1.5f, -2.25f, 3.7f, 100.125f, -0.001f };
static int fbits(float f) { floatint_t t; t.f = f; return t.i; }
#define PICK(a) a[rnd(ARRAY_LEN(a))]

static void table_address(void);
static void int_tree(int depth) {
	static const int ops[] = { OP_ADD, OP_SUB, OP_MULI, OP_BAND, OP_BOR, OP_BXOR, OP_LSH, OP_RSHI, OP_RSHU, OP_ADD, OP_ADD };
	int k = depth ? rnd(7) : 0;
	if (k < 2) { int s = rnd(3); if (rnd(2)) konst(PICK(ints)); else if (rnd(2)) local4(L_V + s * 16); else { local4(L_V + s * 16 + 8); o1(OP_LOAD4); } }
	else if (k < 5) { int_tree(depth - 1); int_tree(depth - 1); o1(PICK(ops)); }
	else { table_address(); if (rnd(2)) o1(OP_LOAD4); else if (rnd(2)) { o1(OP_LOAD1); if (rnd(2)) o1(OP_SEX8); } else { o1(OP_LOAD2); if (rnd(2)) o1(OP_SEX16); } }
}
/* table + (index & 31) * 4 + a small offset, put together in one of several ways */
static void table_address(void) {
	int way = rnd(4);
	if (way == 0) { local4(L_V + 60); int_tree(0); konst(31); o1(OP_BAND); konst(2); o1(OP_LSH); o1(OP_ADD); }
	else if (way == 1) { int_tree(0); konst(31); o1(OP_BAND); konst(2); o1(OP_LSH); konst(SY_TABLE); o1(OP_ADD); }
	else if (way == 2) { konst(SY_TABLE); int_tree(0); konst(31); o1(OP_BAND); o1(OP_ADD); }
	else { o5(OP_LOCAL, L_V); int_tree(0); konst(15); o1(OP_BAND); o1(OP_ADD); }
	if (rnd(2)) { konst(rnd(16)); o1(OP_ADD); }
}
static void float_tree(int depth) {
	static const int ops[] = { OP_ADDF, OP_ADDF, OP_SUBF, OP_MULF, OP_MULF };
	int k = depth ? rnd(5) : 0;
	if (k == 0) { if (rnd(4) == 0) konst(fbits(PICK(tame))); else { local4(L_V + 64); if (rnd(2)) { konst(rnd(8) * 4); o1(OP_ADD); } o1(OP_LOAD4); } }
	else { float_tree(depth - 1); float_tree(depth - 1); o1(PICK(ops)); }
}
static void compare(int op, int a, int b, int va, int vb) {
	int yes, end;
	prepare(0, va); prepare(1, vb);
	push(a, 0, va); push(b, 1, vb); yes = hole(op);
	konst(0); arg(12); konst(sy_id); arg(8); send(); end = hole(OP_CONST); o1(OP_JUMP);
	here(yes); konst(1); arg(12); konst(sy_id++); arg(8); send(); here(end);
}
/* A branch with entries left on the stack at both ends. */
static void compare_live(int op, int form, int va, int vb) {
	int yes, end;
	prepare(0, va); prepare(1, vb);
	push(form, 0, va); push(1, 1, vb); push(3, 0, va); push(1, 1, vb); yes = hole(op);
	konst(100); o1(OP_ADD); end = hole(OP_CONST); o1(OP_JUMP);
	here(yes); konst(200); o1(OP_ADD);
	here(end); o1(OP_SUB); arg(12); konst(sy_id++); arg(8); send();
}
static void synth_program(void) {
	static const int iops[] = { OP_ADD, OP_SUB, OP_DIVI, OP_DIVU, OP_MODI, OP_MODU, OP_MULI, OP_MULU, OP_BAND, OP_BOR, OP_BXOR, OP_LSH, OP_RSHI, OP_RSHU };
	static const int fops[] = { OP_ADDF, OP_SUBF, OP_DIVF, OP_MULF };
	static const int uops[] = { OP_SEX8, OP_SEX16, OP_NEGI, OP_BCOM, OP_CVIF, OP_NEGF, OP_CVFI };
	int i, j, k, a, b, main_at, other, third, sw[4], done[4], top, deflt, call_fix[3];
	/* vmMain: picks a part by command number */
	o5(OP_ENTER, FRAME);
	o1(OP_IGNORE); o1(OP_BREAK);
	local4(FRAME + 8); konst(1); other = hole(OP_EQ); local4(FRAME + 8); konst(2); third = hole(OP_EQ);
	main_at = hole(OP_CONST); o1(OP_JUMP);
	/* command 1: nested entry; the table switch */
	here(other);
	for (i = 0; i < 6; i++) {
		konst(i); arg(8); konst(i); arg(12); send();
		o5(OP_LOCAL, L_OUT); konst(i); o1(OP_STORE4);
		local4(L_OUT); konst(3); deflt = hole(OP_GTI);
		local4(L_OUT); konst(2); o1(OP_LSH); konst(2048 + i * 16); o1(OP_ADD); o1(OP_LOAD4); o1(OP_JUMP);
		for (k = 0; k < 4; k++) { sy_jt[sy_njt++] = sy_ic; konst(1000 + k * i); arg(12); done[k] = hole(OP_CONST); o1(OP_JUMP); }
		here(deflt); konst(-5); arg(12);
		for (k = 0; k < 4; k++) here(done[k]);
		konst(sy_id++); arg(8); send();
	}
	local4(FRAME + 12); o5(OP_LEAVE, FRAME);
	/* command 2: a nested call while entries are on the stack; its argument counts down */
	here(third);
	local4(FRAME + 12); konst(297); top = hole(OP_LEI);
	local4(FRAME + 12); konst(3); o1(OP_MULI);
	konst(2); arg(8); local4(FRAME + 12); konst(1); o1(OP_SUB); arg(12); konst(-2); o1(OP_CALL); o1(OP_ADD);
	local4(FRAME + 12); o1(OP_SUB); o5(OP_LEAVE, FRAME);
	here(top); konst(17); o5(OP_LEAVE, FRAME);
	(void)sw; (void)call_fix;
	/* int identity(x), int sum(a, b), int fact(n) */
	f_identity = o5(OP_ENTER, 16); local4(24); o5(OP_LEAVE, 16);
	f_sum = o5(OP_ENTER, 24); local4(32); local4(36); o1(OP_ADD); o5(OP_LEAVE, 24);
	f_fact = o5(OP_ENTER, 24); local4(32); konst(1); top = hole(OP_GTI); konst(1); o5(OP_LEAVE, 24);
	here(top); local4(32); local4(32); konst(1); o1(OP_SUB); arg(8); konst(f_fact); o1(OP_CALL); o1(OP_MULI); o5(OP_LEAVE, 24);

	/* int bump(p): adds 1000 to *p */
	f_bump = o5(OP_ENTER, 16); local4(24); local4(24); o1(OP_LOAD4); konst(1000); o1(OP_ADD); o1(OP_STORE4); konst(5); o5(OP_LEAVE, 16);

	here(main_at);
	set_local(L_V + 12, SY_OUT + 4); set_local(L_V + 60, SY_TABLE); set_local(L_V + 64, SY_TABLE + 128);
	for (i = 0; i < ARRAY_LEN(iops); i++) for (a = 0; a < 6; a++) for (b = 0; b < 6; b++) {
		int va = PICK(ints), vb = PICK(ints); if (iops[i] >= OP_DIVI && iops[i] <= OP_MODU && !vb) vb = -1;
		prepare(0, va); prepare(1, vb); REPORT((push(a, 0, va), push(b, 1, vb), o1(iops[i])));
	}
	for (i = 0; i < ARRAY_LEN(fops); i++) for (a = 0; a < 6; a++) for (b = 0; b < 6; b++) {
		int va = fbits(floats[rnd(17)]), vb = fbits(floats[2 + rnd(15)]);
		if (a == 4) a = 5; if (b == 4) b = 5;
		prepare(0, va); prepare(1, vb); REPORT((push(a, 0, va), push(b, 1, vb), o1(fops[i])));
	}
	for (i = 0; i < ARRAY_LEN(uops); i++) for (j = 0; j < (i < 5 ? ARRAY_LEN(ints) : ARRAY_LEN(floats)); j++) for (a = 0; a < 4; a++) {
		int v = i < 5 ? ints[j] : fbits(floats[j]); prepare(0, v); REPORT((push(a, 0, v), o1(uops[i])));
	}
	for (i = OP_EQ; i <= OP_GEF; i++) for (a = 0; a < 6; a++) for (b = 0; b < 6; b++) for (k = 0; k < 2; k++) {
		int fl = i >= OP_EQF, va = fl ? fbits(PICK(floats)) : PICK(ints), vb = fl ? fbits(PICK(floats)) : PICK(ints);
		if (rnd(4) == 0) vb = va;
		if (fl && a == 4) a = 5; if (fl && b == 4) b = 5;
		compare(i, a, b, va, vb);
	}
	for (i = OP_EQ; i <= OP_GEU; i++) for (a = 0; a < 6; a++) compare_live(i, a, PICK(ints), PICK(ints));
	/* loads and stores of each size: unaligned, past the end of memory (masked), at the very end */
	for (i = 0; i < 40; i++) {
		static const int at[] = { SY_TABLE + 1, SY_TABLE + 2, SY_TABLE + 3, 0x40000000 + SY_TABLE + 4, (int)0x80000000 + SY_TABLE, 0x1ffff, 0x1fffe, 0x1fffd, 0x1fffc, 5000 };
		int w = i % 10, v = PICK(ints), size = i % 3; prepare(2, at[w]);
		push(i / 10 % 4, 2, at[w]); konst(v); o1(OP_STORE1 + size);
		REPORT((push(i / 10 % 4, 2, at[w]), o1(OP_LOAD1 + size)));
		REPORT((push(1, 2, at[w]), o1(OP_LOAD4)));
	}
	o5(OP_LOCAL, 128); konst(SY_TABLE); o5(OP_BLOCK_COPY, 40); konst(5000); o5(OP_LOCAL, 128); o5(OP_BLOCK_COPY, 36);
	for (i = 0; i < 10; i++) { REPORT(local4(128 + i * 4)); REPORT((konst(5000 + i * 4), o1(OP_LOAD4))); }
	/* calls with entries waiting on the stack, recursion, function pointers, discarded values */
	prepare(0, 1234); prepare(1, f_fact);
	for (a = 0; a < 6; a++) {
		REPORT((push(a, 0, 1234), push(3, 0, 0), push(5, 0, 99), push(5, 0, 7), o1(OP_MULI), o1(OP_SUB), o1(OP_BXOR)));
		REPORT((push(a, 0, 1234), konst(5), arg(8), konst(6), arg(12), konst(f_sum), o1(OP_CALL), o1(OP_ADD)));
		if (a != 4 && a != 5) REPORT((push(3, 0, 0), konst(9), arg(8), push(a, 1, f_fact), o1(OP_CALL), o1(OP_SUB)));
	}
	/* words read before something changes them: a store, an argument, a block copy, a call */
	for (a = 1; a < 5; a++) {
		int l = L_V, g = SY_G;
		prepare(0, 1234); REPORT((push(a, 0, 1234), (a == 2 || a == 3 ? konst(g) : (void)o5(OP_LOCAL, a == 4 ? l + 4 : l)), konst(77), o1(OP_STORE4), push(a, 0, 1234), o1(OP_SUB)));
		prepare(0, 1234); REPORT((push(a, 0, 1234), (a == 2 || a == 3 ? konst(g) : (void)o5(OP_LOCAL, a == 4 ? l + 4 : l)), konst(SY_TABLE), o5(OP_BLOCK_COPY, 4), push(a, 0, 1234), o1(OP_SUB)));
		prepare(0, 1234); REPORT((push(a, 0, 1234), (a == 2 || a == 3 ? konst(g) : (void)o5(OP_LOCAL, a == 4 ? l + 4 : l)), arg(8), konst(f_bump), o1(OP_CALL), o1(OP_MULI), push(a, 0, 1234), o1(OP_SUB)));
		prepare(0, 1234); (a == 2 || a == 3 ? konst(g) : (void)o5(OP_LOCAL, a == 4 ? l + 4 : l)); arg(8); REPORT((push(a, 0, 1234), konst(f_bump), o1(OP_CALL), o1(OP_MULI), push(a, 0, 1234), o1(OP_SUB)));
	}
	konst(9); arg(8); o5(OP_LOCAL, 8); o1(OP_LOAD4); konst(31); arg(8); o5(OP_LOCAL, 8); o1(OP_LOAD4); o1(OP_SUB); arg(12); konst(sy_id++); arg(8); send();
	prepare(1, -1);		/* a system call through a pointer */
	REPORT((push(1, 0, 0), konst(77), arg(8), konst(88), arg(12), push(3, 1, -1), o1(OP_CALL), o1(OP_ADD)));
	o1(OP_PUSH); o1(OP_POP); konst(1); o1(OP_POP); push(3, 0, 0); o1(OP_POP);
	/* random expressions */
	prepare(0, 12345); prepare(1, 3); prepare(2, -7); set_local(L_V + 12, SY_OUT + 4); set_local(L_V + 60, SY_TABLE); set_local(L_V + 64, SY_TABLE + 128);
	for (i = 0; i < 500; i++) REPORT(int_tree(1 + i % 4));
	for (i = 0; i < 500; i++) REPORT(float_tree(1 + i % 4));
	for (i = 0; i < 200; i++) {
		int yes, end, op = OP_EQ + i % 16; if (i % 3 == 0) { table_address(); o1(OP_LOAD4); konst(rnd(9) * 17); op = OP_EQ + i % 10; } else if (op >= OP_EQF) { float_tree(2); float_tree(2); } else { int_tree(2); int_tree(2); }
		yes = hole(op); konst(0); arg(12); konst(sy_id); arg(8); send(); end = hole(OP_CONST); o1(OP_JUMP);
		here(yes); konst(1); arg(12); konst(sy_id++); arg(8); send(); here(end);
	}
	/* into this same program from a system call */
	konst(1); arg(8); konst(55); arg(12); REPORT((konst(1), arg(8), konst(55), arg(12), konst(-2), o1(OP_CALL)));
	konst(0); o5(OP_LEAVE, FRAME);
}
static void synth_write(int version, const char *path) {
	static int data[1024]; vmHeader_t h; FILE *f = fopen(path, "wb"); int i, hs = version == 2 ? 36 : 32, pad;
	synth_program();
	for (i = 0; i < 32; i++) data[SY_TABLE / 4 + i] = i * 17 - 40 + (i % 5 == 0 ? 0x8180 : 0);
	for (i = 0; i < 16; i++) data[SY_TABLE / 4 + 32 + i] = fbits(tame[i % 8] * (i + 1));
	for (i = 0; i < sy_njt; i++) data[2048 / 4 + i] = sy_jt[i];
	pad = -sy_n & 3; memset(&h, 0, sizeof h);
	h.vmMagic = version == 2 ? VM_MAGIC_VER2 : VM_MAGIC; h.instructionCount = sy_ic; h.codeOffset = hs; h.codeLength = sy_n;
	h.dataOffset = hs + sy_n + pad; h.dataLength = sizeof data; h.litLength = 0; h.bssLength = 0x10000 + 0x4000; h.jtrgLength = sy_njt * 4;
	fwrite(&h, hs, 1, f); fwrite(sy_code, sy_n + pad, 1, f); fwrite(data, sizeof data, 1, f); if (version == 2) fwrite(sy_jt, 4, sy_njt, f); fclose(f);
}
