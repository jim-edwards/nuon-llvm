; Packet errors are reported at the opening brace.
; RUN: not llvm-mc -triple=nuon %s -o %t 2>&1 | FileCheck %s

; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: more than one ALU instruction in a packet
	{ add r1,r2
	  sub r3,r4
	}
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: only one instruction per packet can use a 32-bit operand
	{ add #$12345678,r1,r2
	  mv_s #$12345678,r3
	}
; CHECK: :[[@LINE+2]]:{{[0-9]+}}: error: packets cannot be nested
	{ add r1,r2
	{ add r1,r2
	}
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: unknown instruction 'frob'
	frob r1,r2
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: this form of mul writes its second source register
	mul r1,r2,>>#3,r4
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: invalid operand for instruction
	add r1,v2
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: bit number must be 0 to 31
	bset #32,r1
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: invalid instruction form
	sat #32,r1,r2
; CHECK: :[[@LINE+1]]:{{[0-9]+}}: error: invalid operand for instruction
	butt r1,r2,r3
; CHECK: :[[@LINE+2]]:{{[0-9]+}}: error: '}' without '{'
	add r1,r2
	}
