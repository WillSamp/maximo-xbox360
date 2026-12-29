/* O Xenia pula rldic (ppc_emit_alu.cc) sem avisar. Duas instrucoes que ele conhece, mesmo resultado: limpa em cima e desloca; se a mascara da a volta, limpa e gira. */
__asm__(".macro rldic ra, rs, sh, mb\n\t.if (\\mb + \\sh) < 64\n\trldicl \\ra, \\rs, 0, \\mb + \\sh\n\trldicr \\ra, \\ra, \\sh, 63 - \\sh\n\t.else\n\trldicl \\ra, \\rs, 0, \\mb + \\sh - 64\n\trldicl \\ra, \\ra, \\sh, 0\n\t.endif\n.endm\n");

/* O mesmo com mcrf (copia de um campo de condicao): quatro cror. Desde a versao 47 o compilador usa mcrf em ~200 lugares e, sem isto, o Xenia trava logo no comeco. */
__asm__(".macro mcrf d, s\n\tcror 4*\\d+0, 4*\\s+0, 4*\\s+0\n\tcror 4*\\d+1, 4*\\s+1, 4*\\s+1\n\tcror 4*\\d+2, 4*\\s+2, 4*\\s+2\n\tcror 4*\\d+3, 4*\\s+3, 4*\\s+3\n.endm\n");
