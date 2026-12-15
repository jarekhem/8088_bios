;=========================================================================
; cpu.inc - Detect and print CPU type and FPU presence
;-------------------------------------------------------------------------
;
; Compiles with NASM 2.13.02, might work with other versions
;
; Copyright (C) 2010 - 2023 Sergey Kiselev.
; Provided for hobbyist use on the Xi 8088 and Micro 8088 boards.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.
;
; This program is distributed in the hope that it will be useful,
; but WITHOUT ANY WARRANTY; without even the implied warranty of
; MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
; GNU General Public License for more details.
;
; You should have received a copy of the GNU General Public License
; along with this program.  If not, see <http://www.gnu.org/licenses/>.
;
;=========================================================================

flags_tf	equ	0100h		; TF flag - enables single-step

;=========================================================================
; detect_cpu - detect and print CPU type
; Note:
;	- Designed to detect 8088, 80C88, and V20 CPU. Likely will return
;	  incorrect results if used on other CPU types.
;-------------------------------------------------------------------------
detect_cpu:
	push	ax
	push	si
	mov	al,e_cpu_detect
	out	post_reg,al

	mov	si,msg_cpu
	call	print

; test for NEC V20
	mov	ax,0101h
	aad	10h			; NEC V20 ignores the argument
	cmp	al,0Bh			; and always does AL = AL * 0Ah + AH
	je	.nec_v20

; not NEC V20, test for various 8088 versions
.i8088:					; 8088 - NMOS version of 8088
	cli				; disable interrupts
	push	ds
	xor	ax,ax
	mov	ds,ax			; interrupt table segment
	mov	ax,.int_01		; new int 01h offset
	xchg	ax,word [4]		; switch with original int 1 offset
	push	ax			; save to stack
	mov	ax,cs			; new int 01h segment
	xchg	ax,word [6]		; switch with original int 1 segment
	push	ax			; save to stack
	pushf				; push flags to stack (save)
	pushf				; push flags to stack (modify)
	pop	ax			; and move them to AX
	or	ax,flags_tf		; set TF
	push	ax
	xor	ax,ax			; AX = 0
	popf				; load modified value to FLAGS register
					; enable single-step
	nop
	push	ds			; Harris 80C88 disables interrupts
					; after PUSH SREG instructions
.push_sreg:				; and will not single-step to here
	pop	ds			; 1981 and newer 8088 disable interrupts
					; after modifying segment registers
.pop_sreg:				; and will not single-step to here
	nop
	popf				; restore original FLAGS, disable
					; single-step

	pop	si			; get original int 01h segment
	mov	word [6],si		; save it to interrupt table
	pop	si			; get original int 01h offset
	mov	word [4],si		; save it to interrupt table
	pop	ds
	sti				; enable interrupts
	cmp	ax,0001h		; if AX = 0001h - we have INTEL (C) 1978
	jz	.i8088_78

	cmp	ax,0002h
	jz	.i8088_81

.harris:				; Harris / Intersil 80C88
	mov	si,msg_cpu_harris
	call	print
	jmp	.cpu_freq

.i8088_78:
	mov	si,msg_cpu_8088_78
	call	print
	jmp	.cpu_freq

.i8088_81:
	mov	si,msg_cpu_8088_81
	call	print
	jmp	.cpu_freq

.nec_v20:
%ifdef MACHINE_HOMEBREW8088 or MACHINE_V50SBC
; Test for NEC V40
; NEC V40 has on-chip configuration registers at 0FFE0h-0FFFFh I/0 addresses.
; The code below tries to modify the value of 0FFFE0 register and read it back.
; If the value is stored, it is assumed to be a NEC V40 CPU
	push	dx
	mov	dx,0FFE0h	; Use 0FFFE0h register for V40 tests
	in	al,dx		; read the original value
	mov	ah,al		; store the orginal value in AH
	xor	al,0FFh		; invert all the bits
	out	dx,al		; write the inverted value
	in	al,dx		; read it back
	xor	al,0FFh		; invert all the bits again
	cmp	al,ah		; compare with the original value
	jne	.not_v40
	out	dx,al		; write the original value
	in	al,dx		; read it back again
	cmp	al,ah		; compare with the original value
	jne	.not_v40
	pop	dx
%ifdef MACHINE_HOMEBREW8088
	mov	si,msg_cpu_nec_v40
%elifdef MACHINE_V50SBC
	mov	si,msg_cpu_nec_v50
%endif
	call	print
	jmp	.cpu_freq

.not_v40:
	pop	dx
%endif ; MACHINE_HOMEBREW8088 or MACHINE_V50SBC
	mov	si,msg_cpu_nec_v20
	call	print

.cpu_freq:

%ifdef TURBO_MODE
%ifdef BIOS_SETUP
; print CPU clock frequency

	mov	si,msg_at
	call	print

	push	ax
	call	get_config_a		; read BIOS configuration byte A
	call	print_cpu_clk
	pop	ax

%endif ; BIOS_SETUP
%endif ; TURBO_MODE

	mov	si,msg_crlf
	call	print

	cmp	ax,0001h		; if AX = 0001h - we have INTEL (C) 1978
	jnz	.exit
	mov	si,msg_cpu_bug
	call	print



.exit: 
%ifdef MACHINE_HOMEBREW8088 or MACHINE_V50SBC
	call	.estimate_clock
%endif ; MACHINE_HOMEBREW8088
	pop	si
	pop	ax
	ret

%ifdef MACHINE_V50SBC
; Measure NEC V50HL CPU core clock frequency in silicon via TCKS + PIT Ch0/Ch2:
;   - PIT Ch0 (CS0=1) clocked by external 1.193182 MHz TCLK (reference)
;   - PIT Ch2 (CS2=0, PS=00) clocked by internal CLKOUT / 2 = F_gen / 4
;   - F_gen [10 kHz units] = (delta_c2 * 5250) / (delta_c0 * 11)
;   - F_cpu = F_gen / divider (from SBCR bits 4:3: /2, /4, /8, /16)
.estimate_clock:
	push	ax
	push	bx
	push	cx
	push	dx
	push	si
	mov	si,msg_est
	call	print

	pushf
	cli

	in	al,ppi_pb_reg		; save Port B (0x61)
	push	ax
	and	al,0FCh			; Gate 2 = 0, Speaker data = 0
	out	ppi_pb_reg,al

	mov	dx,TCKS
	in	al,dx			; save original TCKS (0x1C)
	push	ax

	; Program Ch0 (Mode 0, 0xFFFF) and Ch2 (Mode 0, 0xFFFF)
	mov	al,30h
	out	pit_ctl_reg,al
	mov	al,0FFh
	out	pit_ch0_reg,al
	out	pit_ch0_reg,al

	mov	al,0B0h
	out	pit_ctl_reg,al
	mov	al,0FFh
	out	pit_ch2_reg,al
	out	pit_ch2_reg,al

	; Switch Ch2 clock to CLKOUT / 2 (CS2=0, PS=00), keep Ch0/Ch1 on TCLK
	pop	ax
	push	ax
	and	al,0ECh
	out	dx,al

	; Enable Gate 2 (bit 0 = 1), keep speaker off (bit 1 = 0)
	in	al,ppi_pb_reg
	and	al,0FDh
	or	al,01h
	out	ppi_pb_reg,al

	; Simultaneous Read-Back Latch Ch0 + Ch2 (0xD6) -> start counts
	mov	al,0D6h
	out	pit_ctl_reg,al
	in	al,pit_ch0_reg
	mov	bl,al
	in	al,pit_ch0_reg
	mov	bh,al			; BX = c0_start
	in	al,pit_ch2_reg
	mov	cl,al
	in	al,pit_ch2_reg
	mov	ch,al			; CX = c2_start

.wait_ref:
	xor	al,al			; latch Ch0
	out	pit_ctl_reg,al
	in	al,pit_ch0_reg
	mov	ah,al
	in	al,pit_ch0_reg
	xchg	al,ah			; AX = cur_c0
	mov	si,bx
	sub	si,ax			; SI = elapsed Ch0 ticks
	cmp	si,2386			; ~2.0 ms @ 1.193182 MHz
	jb	short .wait_ref

	; Simultaneous Read-Back Latch Ch0 + Ch2 (0xD6) -> end counts
	mov	al,0D6h
	out	pit_ctl_reg,al
	in	al,pit_ch0_reg
	mov	dl,al
	in	al,pit_ch0_reg
	mov	dh,al
	sub	bx,dx			; BX = delta_c0

	in	al,pit_ch2_reg
	mov	dl,al
	in	al,pit_ch2_reg
	mov	dh,al
	sub	cx,dx			; CX = delta_c2

	; Restore TCKS, Port B, and PIT Ch0 Mode 3 (18.2 Hz)
	pop	ax
	mov	dx,TCKS
	out	dx,al
	pop	ax
	out	ppi_pb_reg,al

	mov	al,36h
	out	pit_ctl_reg,al
	xor	al,al
	out	pit_ch0_reg,al
	out	pit_ch0_reg,al

	popf

	xor	ax,ax
	test	bx,bx
	jz	short .print_mhz	; guard against div-by-zero

	mov	ax,11
	mul	bx
	mov	bx,ax			; BX = delta_c0 * 11

	mov	ax,5250
	mul	cx			; DX:AX = delta_c2 * 5250
	div	bx			; AX = F_gen [10 kHz units], DX = rem

	shl	dx,1
	cmp	dx,bx
	jb	short .apply_div
	inc	ax

.apply_div:
	mov	dx,SBCR
	mov	bx,ax			; BX = F_gen [10 kHz units]
	in	al,dx			; bits 4:3 -> 00:/2, 08:/4, 10:/8, 18:/16
	and	al,18h
	mov	cl,3
	shr	al,cl
	inc	al			; CL = shift count 1..4
	mov	cl,al
	mov	ax,bx
	shr	ax,cl			; divide F_gen by 2/4/8/16
	adc	ax,0			; round half-up

.print_mhz:
	mov	bl,100
	div	bl			; AL = MHz, AH = hundredths

	mov	bx,ax
	xor	ah,ah
	call	print_dec		; Integer part
	mov	ax,0E2Eh		; decimal point
	int	10h
	xor	ah,ah
	mov	al,bh
	cmp	al,10
	jae	short .two_digits
	push	ax
	mov	ax,0E30h		; leading zero
	int	10h
	pop	ax

.two_digits:
	call	print_dec
	mov	si,msg_mhz
	call	print
	mov	si,msg_crlf
	call	print

	pop	si
	pop	dx
	pop	cx
	pop	bx
	pop	ax
	ret

%elifdef MACHINE_HOMEBREW8088
; Estimate CPU clock frequency
; Algorithm:
; Run a cycle that's setup + a loop of 100 "AAA".
; That takes N ticks of the timer, and it includes N1 of actual operations + N2 wait-states from loading the instructions.
; Then run similar setup + a loop of 100 "AAM".  That takes M ticks, which is M1 actual operations + N2 wait states.
; So M - N will remove the "wait state" factor and be how many ticks it took to do "the difference in work between 100 AAAs and 100 AAMs"
; Since that's a fixed number of CPU cycles, the M-N value is an inverse of the CPU clock and we can divide by a constant (determined experimentally) to get a reasonable MHz figure
; independent of wait-states.  Note this does not compensate for external variations (i. e. DRAM refresh or a device that seizes the bus)
; It's not hyper-accurate-- it's often off by a few hundred KHz, and it can vary from run to run due to timer noise, but it should be enough to differentiate the major speed grades
; A further possible cleanup would be to "bin" the results-- anything below 5MHz as 4.77, anything 7.5-8.5 as 8, etc.
.estimate_clock:
	push	dx
	push	ax
	push	cx
	push	bx
	push	si
	mov	si,msg_est
	cli				; Disable interrupts for better accuracy
	call	print

	call	io_wait_latch
	push	ax
	xor	ax,ax
; Must be unrolled or it behaves inconsistently on different waitstates IME
	%rep 100
	aam
	%endrep
	call	io_wait_latch
	sti
	pop	bx
	cmp	ax,bx
	jae	.second_scan_is_bigger_simple
	sub	bx,ax
	jmp	.sub_done_simple

.second_scan_is_bigger_simple:
	mov	cx,0FFFFh
	sub	cx,ax
	add	bx,cx

.sub_done_simple:
	push	bx	; Save the runtime for the faster instruction
	cli
	call	io_wait_latch
	push	ax
	xor	ax,ax
	%rep 100
	mul	cl
	%endrep
	call	io_wait_latch
	sti
	pop	bx
	cmp	ax,bx
	jae	.second_scan_is_bigger
	sub	bx,ax
	jmp	.sub_done

.second_scan_is_bigger:
	mov	cx,0FFFFh
	sub	cx,ax
	add	bx,cx

.sub_done:
	pop	ax	; pull the count from the simple run
	sub	bx,ax
	; We'd expect BX to be the amount of clock ticks corresponding to (some large number) more cycles


;	mov ax,bx			; Refinement tool:  Display the number of clock ticks the loop generated.
;	call	print_dec		; Uncomment this code and run it on your machine and it will say things like "244 ticks ~ 8.00MHz"
;	mov	si,msg_ticks   ; Calculate (number of ticks) * 100 * (CPU actual MHz)
;	call	print			; and place it in DX:AX as the "clock divider" for the CPU type you're using in the code below
;	mov	ax,0E20h
;	int	10h

	mov	ax,0101h		; Repeat the NEC CPU test
	aad	10h			; NEC V20 ignores the argument
	cmp	al,0Bh			; and always does AL = AL * 0Ah + AH
	jne	.clock_divider_8088
	mov	dx,03h			; "Clock Divider" for NEC CPUs.  Value was based on an 10MHz V40: ~214 ticks, so the expected value is 1000*214 = 214000 = 343F0H
	mov	ax,43F0h		; On the V-series, AAM is faster than MUL (by quite a bit), so a large difference for the clock speed is expected.
	jmp	.clock_divider_set

.clock_divider_8088:
	neg	bx			; "Clock Divider" for 8088 CPUs.  Value was based on a 4.77MHz 8088: It shows as 65186 ticks, but on an 8088, MUL is faster than AAM
	mov	dx,0002h		; This means that BX is negative here, so flip the sign and we get 349 ticks... 349 ticks * 477  = 166473 = 28A49H.
	mov	ax,8A49h

.clock_divider_set:
	div	bx
	mov	bx,100			; Split to integer and fractional parts
	div	bl

	mov	bx,ax
	xor	ah,ah
	call	print_dec		; Integer part
	mov 	ax,0E2Eh		; decimal point
	int	10h
	xor	ah,ah
	mov	al,bh
	cmp	al,10
	jae	.two_digits
	push	ax
	mov	ax,0E30h		; leading zero
	int	10h
	pop	ax

.two_digits:
	call	print_dec
	mov	si,msg_mhz
	call	print
	mov	si,msg_crlf
	call	print
	pop	dx
	pop	si
	pop	bx
	pop	cx
	pop	ax
	ret
%endif

; stack frame after "push bp"
; BP - word [BP]
; IP - word [BP+2]
; CS - word [BP+4]
; FLAGS - word [BP+6]
.int_01:
	push	bp
	mov	bp,sp
	cmp	word [bp+2],.pop_sreg	; if IP = .pop_sreg we have '78 CPU
	jne	.1
	mov	al,01h			; (C) INTEL '79
	jmp	.int_01_exit
.1:
	cmp	word [bp+2],.push_sreg	; if IP = .push_sreg it is not Harris
	jne	.int_01_exit
	mov	al,02h			; not Harris / Intersil 80C88
.int_01_exit:
	pop	bp
	iret

;=========================================================================
; detect_fpu - detect and print FPU (mathematics coprocessor) presence
;-------------------------------------------------------------------------
test_word	equ	03FEh		; right at the end of interrupt table
detect_fpu:
	push	ax
	push	cx
	push	si
	mov	al,e_fpu_detect
	out	post_reg,al

	mov	si,msg_fpu
	call	print
	fninit				; initialize coprocessor
	mov	cx,3
.wait:
	loop	.wait			; wait for coprocessor to initialize
					;   (can't use fwait, since it could
					;   be no coprocessor at all)
	mov	cx,word [test_word]	; save test_word to CX
	mov	word [test_word],0000h	; clear space for control word
	fnstcw	word [test_word]	; store control word
	cmp	word [test_word],03FFh	; 8087 sets control word to 03FFh
	jne	.no_fpu			;   after finit

.fpu:
	mov	si,msg_fpu_present
	call	print
	or	word [equipment_list],equip_fpu ; update equipment word
	jmp	.exit

.no_fpu:

	mov	si,msg_absent
	call	print

.exit:
	mov	word [test_word],cx	; restore initial value of test_word

	pop	si
	pop	cx
	pop	ax
	ret

%ifdef MACHINE_FE2010A
;=========================================================================
; detect_chipset - detect and print chipset type
; Input:
;	none
; Output:
;	none
; Note: This subroutine also disables DRAM refresh on both FE2010A and PT8010AF
;-------------------------------------------------------------------------
detect_chipset:
	push	ax
	push	si
	mov	si,msg_chipset
	call	print
	mov	si,msg_fe2010a
	mov	al,54h			; channel 1, LSB only, mode 2, binary
	out	pit_ctl_reg,al		; used for DRAM refresh on IBM PC/XT/AT
	mov	al,12h			; or for delays (using port_b, bit 4)
        out     pit_ch1_reg,al		; pulse every 15ms
	mov	al,40h			; this disables refresh on FE2010A
	out	pit_ctl_reg,al		; but not on PT8010AF
	in	al,pit_ch1_reg
	cmp	al,12h			; should be 12h on FE2010A
	je	.print_chipset
	mov	si,msg_pt8010af

.print_chipset:
	call	print
	mov	al,54h			; channel 1, LSB only, mode 2, binary
	out	pit_ctl_reg,al		; this disables memory refresh
	pop	ax
	pop	si
	ret

%endif ; MACHINE_FE2010A

%ifdef TURBO_MODE
%ifdef BIOS_SETUP
;=========================================================================
; print_cpu_clk - Print CPU clock frequency
; Input:
;	AL - NVRAM CPU clock frequency configuration (bits 1:0)
;		0 - 4.77 MHz / Normal
;		1 - 7.16 MHz / Turbo
;		2 - 9.55 MHz (FE2010A)
; Output:
;	none
;-------------------------------------------------------------------------
print_cpu_clk:
	push	ax
	push	si
	and	al,nvram_trbo_mask	; get turbo bits
%ifdef MACHINE_FE2010A
	mov	si,msg_clk_7_16mhz
	cmp	al,1
	je	.print
	mov	si,msg_clk_9_55mhz
	cmp	al,2
	je	.print
%endif ; MACHINE_FE2010A
%ifdef MACHINE_XI8088
	mov	si,msg_clk_turbo
	cmp	al,1
	je	.print
%endif ; MACHINE_XI8088
	mov	si,msg_clk_4_77mhz

.print:
	call    print
	pop	si
	pop	ax
	ret
%endif ; BIOS_SETUP

;=========================================================================
; set_cpu_clk - Set CPU clock frequency
; Input:
;	AL - NVRAM CPU clock frequency configuration
;		0 - 4.77 MHz / Normal
;		1 - 7.16 MHz / Turbo
;		2 - 9.55 MHz (FE2010A)
; Output:
;	none
;-------------------------------------------------------------------------
set_cpu_clk:
%ifdef MACHINE_FE2010A
	cmp	al, 1 
	je	set_cpu_clk_7_16mhz
	cmp	al, 2
	je	set_cpu_clk_9_55mhz
	jmp	set_cpu_clk_4_77mhz   
%endif ; MACHINE_FE2010A
%ifdef MACHINE_XI8088
	cmp	al,1
	je	set_cpu_clk_turbo
	jmp	set_cpu_clk_4_77mhz   
%endif ; MACHINE_XI8088
	ret

;=========================================================================
; set_cpu_clk_4_77mhz - Set CPU clock at 4.77 MHz
; set_cpu_clk_7_16mhz - Set CPU clock at 7.16 MHz
; set_cpu_clk_9_55mhz - Set CPU clock at 9.55 MHz
; set_cpu_clk_turbo - Set CPU clock at turbo frequency (system dependent)
; Input:
;	none
; Output:
;	none
;-------------------------------------------------------------------------
%ifdef MACHINE_FE2010A
set_cpu_clk_4_77mhz:
	push ax
	mov	al,byte [equipment_list] ; get lower byte of the equipment list
	and	al,equip_fpu		; isolate FPU installed bit
	or	al,fe_par_disable	; disable memory parity checking
	out	fe_config_reg,al	; clear bits 7-5 - 4.77 MHz CPU clock
	pop ax
	ret

set_cpu_clk_7_16mhz:
	push ax
	call	get_config_a
	mov	ah,al
	mov	al,byte [equipment_list] ; get lower byte of the equipment list
	and	al,equip_fpu		; isolate FPU installed bit
	or	al,fe_par_disable	; disable memory parity checking
	or	al,fe_clk_7_norm	; set bit 6 - 7.15 MHz CPU clock
	test	ah,nvram_fast_ws	; nvram_fast_ws = 1 - Normal wait states
	jnz	.set_config
	or	al,fe_clk_7_fast

.set_config:
	out	fe_config_reg,al
	pop ax
	ret

set_cpu_clk_9_55mhz:
	push ax
	call	get_config_a
	mov	ah,al
	mov	al,byte [equipment_list] ; get lower byte of the equipment list
	and	al,equip_fpu		; isolate FPU installed bit
	or	al,fe_par_disable	; disable memory parity checking
	or	al,fe_clk_9_norm	; set bit 7 - 9.54 MHz CPU clock
	test	ah,nvram_fast_ws
	jnz	.set_config		; nvram_fast_ws = 1 - Normal wait states
	or	al,fe_clk_9_fast

.set_config:
	out	fe_config_reg,al
	pop ax
	ret
%endif ; MACHINE_FE2010A
%ifdef MACHINE_XI8088
set_cpu_clk_4_77mhz:
	push	ax
	in	al,ppi_pb_reg
	and	al,0FBh			; clear bit 2 (turbo enable bit)
	out	ppi_pb_reg,al
	pop	ax
	ret

set_cpu_clk_turbo:
	push	ax
	in	al,ppi_pb_reg
	or	al,04h			; set bit 2 (turbo enable bit)
	out	ppi_pb_reg,al
	pop	ax
	ret
%endif ; MACHINE_XI8088
%endif ; TURBO_MODE

%ifdef MACHINE_V50SBC
;=========================================================================
; v50_init_clk_from_dip - Read DIP-4 (P15) & DIP-5 (P14) from KBC Port 1
;                         and apply V50HL SBCR divider + Turbo LED (P21)
;   DIP-4=OFF, DIP-5=OFF -> /2  (00h, Turbo LED ON)
;   DIP-4=OFF, DIP-5=ON  -> /4  (08h, Turbo LED OFF)
;   DIP-4=ON,  DIP-5=OFF -> /8  (10h, Turbo LED OFF)
;   DIP-4=ON,  DIP-5=ON  -> /16 (18h, Turbo LED OFF)
;-------------------------------------------------------------------------
v50_init_clk_from_dip:
	push	ax
	pushf
	cli
	mov	al,kbc_cmd_kbd_dis
	call	kbc_write_command
	jc	short .default_div2
	call	kbc_flush
	mov	al,kbc_cmd_rd_in	; 0xC0: Read KBC Input Port (Port 1)
	call	kbc_write_command
	jc	short .default_div2
	call	kbc_data_read
	jc	short .default_div2
	; Invert DIP-4 (bit 5) and DIP-5 (bit 4), shift to SBCR bits 4:3
	xor	al,30h
	shr	al,1
	and	al,18h
	jmp	short .got_div
.default_div2:
	xor	al,al			; fallback: /2 (max frequency)
.got_div:
	push	ax
	mov	al,kbc_cmd_kbd_ena
	call	kbc_write_command
	pop	ax
	popf
	call	v50_set_clk_div
	pop	ax
	ret

;=========================================================================
; v50_clk_div2 / div4 / div8 - Preset CPU divider + Turbo LED helpers
;-------------------------------------------------------------------------
v50_clk_div2:
	push	ax
	mov	al,00h
	call	v50_set_clk_div
	pop	ax
	ret

v50_clk_div4:
	push	ax
	mov	al,08h
	call	v50_set_clk_div
	pop	ax
	ret

v50_clk_div8:
	push	ax
	mov	al,10h
	call	v50_set_clk_div
	pop	ax
	ret

;=========================================================================
; v50_set_clk_div - Set V50HL SBCR divider and update /TBLED (KBC P21)
; Input:
;	AL = divider bits (00h=/2, 08h=/4, 10h=/8, 18h=/16)
; Output:
;	all registers and flags preserved; LED ON iff divider == /2 (00h)
;-------------------------------------------------------------------------
v50_set_clk_div:
	pushf
	push	ax
	push	bx
	push	dx

	mov	bl,al
	and	bl,18h			; BL = new SBCR bits 4:3
	mov	dx,SBCR
	in	al,dx
	cmp	al,0FFh
	jne	short .sbcr_ok
	xor	al,al
.sbcr_ok:
	and	al,0E7h
	or	al,bl
	out	dx,al

	; Update Turbo LED on KBC Port 2 bit 1 (P21: 0=ON at /2, 1=OFF otherwise)
	cli
	in	al,kbc_status_reg
	test	al,kbc_stat_obf		; don't disturb pending keyboard byte
	jnz	short .led_done
	mov	al,kbc_cmd_kbd_dis
	call	kbc_write_command
	jc	short .led_ena
	mov	al,0D0h			; Read KBC Output Port (Port 2)
	call	kbc_write_command
	jc	short .led_ena
	call	kbc_data_read
	jc	short .led_ena
	or	al,01h			; never pull P20 low
	test	bl,bl			; max speed (/2 -> BL == 0)?
	jz	short .led_on
	or	al,02h			; P21 = 1 -> Turbo LED OFF
	jmp	short .led_write
.led_on:
	and	al,0FDh			; P21 = 0 -> Turbo LED ON
.led_write:
	mov	ah,al
	mov	al,0D1h			; Write KBC Output Port (Port 2)
	call	kbc_send_cmd
.led_ena:
	mov	al,kbc_cmd_kbd_ena
	call	kbc_write_command
.led_done:
	pop	dx
	pop	bx
	pop	ax
	popf
	ret
%endif ; MACHINE_V50SBC
