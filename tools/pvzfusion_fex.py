"""Isolated Windows x64 FEXCore build for pvzfusion. Never modifies the PE32 build."""

if __package__:
    from . import pvz_fex
else:
    import pvz_fex

PROJECT = pvz_fex.ROOT / 'plugins/pvzfusion/fex'
OUT = pvz_fex.ROOT / 'build/pvzfusion/fex'


def patch(src):
    def replace_one(rel, old, new):
        p = src / rel
        text = p.read_text(encoding='utf8')
        if text.count(old) != 1:
            raise ValueError(f'Unexpected patch target in {p}: {old!r}')
        p.write_text(text.replace(old, new, 1), encoding='utf8', newline='\n')

    # This copy uses a private 64-bit yield instruction without the 32-bit gates.
    path = src / 'FEXCore/Source/Interface/Core/OpcodeDispatcher.cpp'
    data = path.read_text(encoding='utf8')
    start = data.index('    if (!Is64BitMode && Literal == 0xf1) {')
    end = data.index(
        '      CalculateDeferredFlags();', data.index('if (!Is64BitMode && Literal == 0xf2)', start)
    )
    data = data[:start] + '    if (Is64BitMode && Literal == 0xf2) {\n' + data[end:]
    path.write_text(data, encoding='utf8', newline='\n')

    # Expose a lightweight DiskCache flush & entry count API so Android hosts
    # that exit via Process.killProcess() never drop queued cache writes.
    replace_one(
        'FEXCore/include/FEXCore/Utils/WorkQueueThread.h',
        '#include <condition_variable>',
        '#include <condition_variable>\n#include <memory>',
    )
    replace_one(
        'FEXCore/include/FEXCore/Utils/WorkQueueThread.h',
        '  void QueueWork(fextl::unique_ptr<WorkItem> Work);',
        """  void QueueWork(fextl::unique_ptr<WorkItem> Work);
  void WaitForIdle() {
    struct SyncState {
      std::mutex DoneMutex;
      std::condition_variable DoneCV;
      bool Done = false;
    };
    struct SyncItem final : WorkItem {
      std::shared_ptr<SyncState> State;
      explicit SyncItem(std::shared_ptr<SyncState> S) : State(std::move(S)) {}
      void Run() override {
        std::lock_guard lk {State->DoneMutex};
        State->Done = true;
        State->DoneCV.notify_all();
      }
    };
    auto State = std::make_shared<SyncState>();
    QueueWork(fextl::make_unique<SyncItem>(State));
    std::unique_lock lk {State->DoneMutex};
    State->DoneCV.wait(lk, [&State] { return State->Done; });
  }""",
    )
    replace_one(
        'FEXCore/Source/Interface/Core/DiskCache.h',
        '    bool IsValidating() const {\n      return Validation;\n    }',
        """    bool IsValidating() const {
      return Validation;
    }
    void Flush() {
      if (Writer) {
        Writer->WaitForIdle();
      }
    }
    size_t GetEntryCount() {
      std::lock_guard Guard(IndexLock);
      return Index.size();
    }""",
    )
    replace_one(
        'FEXCore/include/FEXCore/Core/Context.h',
        '  virtual void InitDiskCache() = 0;',
        """  virtual void InitDiskCache() = 0;
  virtual void FlushDiskCache() {}
  virtual size_t GetDiskCacheEntryCount() { return 0; }""",
    )
    replace_one(
        'FEXCore/Source/Interface/Context/Context.h',
        '  virtual void InitDiskCache() override {}',
        """  virtual void InitDiskCache() override {}
  void FlushDiskCache() override { DiskCache.Flush(); }
  size_t GetDiskCacheEntryCount() override { return DiskCache.GetEntryCount(); }""",
    )

    # Inline Rosetta-style OchaYield trampoline: stay inside ExecuteThread on
    # normal x64->ARM64 callbacks instead of popping callee-saved regs and
    # exiting/re-entering the dispatcher every single call.
    replace_one(
        'FEXCore/include/FEXCore/Core/CoreState.h',
        '  uint64_t ThreadStopHandlerSpillSRA {};',
        """  uint64_t ThreadStopHandlerSpillSRA {};
  uint64_t OchaLoopTopFillSRA {};
  uint64_t OchaThreadStopHandler {};""",
    )
    replace_one(
        'FEXCore/include/FEXCore/Core/CoreState.h',
        '  InternalThreadState* Thread;',
        """  InternalThreadState* Thread;
  uint64_t OchaTrampoline {};""",
    )
    replace_one(
        'FEXCore/Source/Interface/Core/Dispatcher/Dispatcher.cpp',
        '    Ptrs.ThreadStopHandlerSpillSRA = ThreadStopHandlerAddressSpillSRA;',
        """    Ptrs.ThreadStopHandlerSpillSRA = ThreadStopHandlerAddressSpillSRA;
    Ptrs.OchaLoopTopFillSRA = AbsoluteLoopTopAddressFillSRA;
    Ptrs.OchaThreadStopHandler = ThreadStopHandlerAddress;""",
    )
    replace_one(
        'FEXCore/Source/Interface/Core/JIT/BranchOps.cpp',
        """DEF_OP(OchaYield) {
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, ReturningStackLocation));
  add(ARMEmitter::Size::i64Bit, ARMEmitter::Reg::rsp, TMP1.R(), 0);
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, Pointers.ThreadStopHandlerSpillSRA));
  br(TMP1);
}""",
        """DEF_OP(OchaYield) {
  ARMEmitter::ForwardLabel Fallback;
  ARMEmitter::ForwardLabel SlowExit;
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, OchaTrampoline));
  (void)cbz(ARMEmitter::Size::i64Bit, TMP1, &Fallback);
  SpillStaticRegs(TMP2);
  ldr(TMP2, STATE, offsetof(FEXCore::Core::CpuStateFrame, OchaTrampoline));
  mov(ARMEmitter::Size::i64Bit, ARMEmitter::Reg::r0, STATE);
  blr(TMP2);
  (void)cbz(ARMEmitter::Size::i64Bit, ARMEmitter::Reg::r0, &SlowExit);
  mov(ARMEmitter::Size::i32Bit, ENTRY_FILL_SRA_SINGLE_INST_REG, 0);
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, Pointers.OchaLoopTopFillSRA));
  br(TMP1);

  (void)Bind(&SlowExit);
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, ReturningStackLocation));
  add(ARMEmitter::Size::i64Bit, ARMEmitter::Reg::rsp, TMP1.R(), 0);
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, Pointers.OchaThreadStopHandler));
  br(TMP1);

  (void)Bind(&Fallback);
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, ReturningStackLocation));
  add(ARMEmitter::Size::i64Bit, ARMEmitter::Reg::rsp, TMP1.R(), 0);
  ldr(TMP1, STATE, offsetof(FEXCore::Core::CpuStateFrame, Pointers.ThreadStopHandlerSpillSRA));
  br(TMP1);
}""",
    )
    # Bump DiskCache format version because OchaYield codegen changed.
    replace_one(
        'FEXCore/Source/Interface/Core/DiskCache.h',
        '  static constexpr uint16_t FormatVersion = 43;',
        '  static constexpr uint16_t FormatVersion = 44;',
    )


def configure(offline):
    return pvz_fex.configure_fex(PROJECT, OUT, 'FEX-2611.1-pvzfusion64', offline, patch)


def build(offline, jobs, output=None):
    pvz_fex.build_module('pvzfusion', 'pvzfusion', configure(offline), jobs, output)


if __name__ == '__main__':
    pvz_fex.main(build)
