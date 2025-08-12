#include "asmjit/core/codeholder.h"
#include "asmjit/core/compiler.h"
#include "asmjit/x86/x86compiler.h"
#include <cassert>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include <asmjit/core.h>
#include <asmjit/x86.h>

struct instruction_t {
  enum op_t : uint8_t {
    e_ldi,
    e_add,
    e_sub,
    e_beq,
    e_call,
    e_read,
    e_write,
    e_halt,
  } op;
  uint8_t dst;
  uint8_t src1;
  uint8_t src2;
  int32_t imm;
};

typedef void (*ecall_t)();

struct state_t {
  uint8_t *memory;
  uint64_t reg[16];
  uint64_t pc;
  bool running;
  ecall_t ecalls[2];
};

static void ecall_0_failure() { std::cout << "failure\n"; }

static void ecall_1_success() { std::cout << "success\n"; }

static uint64_t read_handler(state_t *state, uint64_t addr) {
  return state->memory[addr];
}

static void write_handler(state_t *state, uint64_t addr, uint64_t val) {
  state->memory[addr] = val;
}

static void ecall_handler(state_t *state, uint64_t number) {
  if (number >= 2)
    throw std::runtime_error("random number");
  state->ecalls[number]();
}

#define state_reg(i) asmjit::x86::ptr(state_ptr, offsetof(state_t, reg) + i * 8)
#define state_pc asmjit::x86::dword_ptr(state_ptr, offsetof(state_t, pc))

struct jit_t {
  jit_t(std::vector<instruction_t> &instructions)
      : instructions(instructions) {}

  void run() {
    state_t state = {};
    state.ecalls[0] = ecall_0_failure;
    state.ecalls[1] = ecall_1_success;
    state.running = true;
    while (state.running) {
      if (!compiled_block.contains(state.pc)) {
        compile_block(state.pc);
      }
      auto fn = reinterpret_cast<void (*)(state_t *)>(compiled_block[state.pc]);
      fn(&state);
    }
  }

  void compile_block(uint64_t pc) {
    asmjit::CodeHolder code_holder;
    code_holder.init(jit_runtime.environment());
    asmjit::x86::Compiler compiler(&code_holder);

    asmjit::FuncNode *func_node = compiler.addFunc(
        asmjit::FuncSignature::build<void, state_t *>()); // void func(state_t*)

    asmjit::x86::Gp state_ptr = compiler.newUIntPtr();
    func_node->setArg(0, state_ptr);

    uint64_t start_pc = pc;

    while (pc < instructions.size()) {
      const auto inst = instructions[pc];

      switch (inst.op) {
      case instruction_t::op_t::e_ldi: {
        asmjit::x86::Gp dst = compiler.newGpq();
        compiler.mov(dst, inst.imm);
        compiler.mov(state_reg(inst.dst), dst);
      } break;
      case instruction_t::op_t::e_add: {
        asmjit::x86::Gp src1 = compiler.newGpq();
        asmjit::x86::Gp src2 = compiler.newGpq();
        compiler.mov(src1, state_reg(inst.src1));
        compiler.mov(src2, state_reg(inst.src2));
        compiler.add(src1, src2);
        compiler.mov(state_reg(inst.dst), src1);
      } break;
      case instruction_t::op_t::e_sub: {
        asmjit::x86::Gp src1 = compiler.newGpq();
        asmjit::x86::Gp src2 = compiler.newGpq();
        compiler.mov(src1, state_reg(inst.src1));
        compiler.mov(src2, state_reg(inst.src2));
        compiler.sub(src1, src2);
        compiler.mov(state_reg(inst.dst), src1);
      } break;
      case instruction_t::op_t::e_beq: {
        asmjit::x86::Gp src1 = compiler.newGpq();
        asmjit::x86::Gp src2 = compiler.newGpq();
        compiler.mov(src1, state_reg(inst.src1));
        compiler.mov(src2, state_reg(inst.src2));
        compiler.cmp(src1, src2);
        asmjit::Label branch_taken = compiler.newLabel();
        compiler.je(branch_taken);
        compiler.mov(state_pc, pc + 1);
        compiler.ret();
        compiler.bind(branch_taken);
        compiler.mov(state_pc, pc + inst.imm);
        compiler.ret();

        compiler.endFunc();
        compiler.finalize();
        void *fn = {};
        if (asmjit::Error err = jit_runtime.add(&fn, &code_holder)) {
          std::cout << err << '\n';
        }
        assert(fn);
        compiled_block[start_pc] = fn;
        return;

      } break;
      case instruction_t::op_t::e_call: {
        asmjit::x86::Gp src1 = compiler.newGpq();
        compiler.mov(src1, inst.imm);
        asmjit::InvokeNode *invoke_node;
        compiler.invoke(
            &invoke_node, (void *)ecall_handler,
            asmjit::FuncSignature::build<void, state_t *, uint64_t>());
        invoke_node->setArg(0, state_ptr);
        invoke_node->setArg(1, src1);

        compiler.mov(state_pc, pc + 1);
        compiler.ret();

        compiler.endFunc();
        compiler.finalize();
        void *fn;
        jit_runtime.add(&fn, &code_holder);
        compiled_block[start_pc] = fn;
        return;

      } break;
      case instruction_t::op_t::e_halt: {
        compiler.mov(
            asmjit::x86::byte_ptr(state_ptr, offsetof(state_t, running)), 0);
        compiler.ret();

        compiler.endFunc();
        compiler.finalize();
        void *fn;
        jit_runtime.add(&fn, &code_holder);
        compiled_block[start_pc] = fn;
        return;

      } break;
      default:
        throw std::runtime_error("unimplemented");
      }
      pc++;
    }
  }

  const std::vector<instruction_t> instructions;
  asmjit::JitRuntime jit_runtime;
  std::map<uint64_t, void *> compiled_block;
};

int main() {
  std::vector<instruction_t> instructions = {
      //                 op dst, src1, src2, imm
      {instruction_t::e_ldi, 1, 0, 0, 4},  // ldi x1 4
      {instruction_t::e_ldi, 4, 0, 0, 5},  // ldi x4 5
      {instruction_t::e_ldi, 8, 0, 0, 9},  // ldi x8 9
      {instruction_t::e_add, 7, 1, 4, 0},  // add x7 x1 x4
      {instruction_t::e_beq, 0, 7, 8, 3},  // beq x7 x8 3
      {instruction_t::e_call, 0, 0, 0, 0}, // ecall 0 // failure +1
      {instruction_t::e_halt, 0, 0, 0, 0}, // halt // +2
      {instruction_t::e_call, 0, 0, 0, 1}, // ecall 1 // success +3
      {instruction_t::e_halt, 0, 0, 0, 0},
  };

  jit_t jit(instructions);
  jit.run();
  return 0;
}
