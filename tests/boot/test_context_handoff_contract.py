#!/usr/bin/env python3
"""Static guard for the real assembly handoff; not hardware evidence."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ContextHandoffContract(unittest.TestCase):
    def test_assembly_finalizes_only_on_incoming_stack(self):
        text = (ROOT / 'arch/x86_64/cpu/switch.S').read_text()
        body = text.split('switch_to:', 1)[1].split('task_trampoline:', 1)[0]
        save = body.index('mov %rsp, (%rdi)')
        change_stack = body.index('mov %r13, %rsp', save)
        finalize = body.index('call task_context_switch_saved', change_stack)
        restore = body.index('pop %r15', finalize)
        self.assertLess(body.index('cli'), save)
        self.assertLess(save, change_stack)
        self.assertLess(change_stack, finalize)
        self.assertLess(finalize, restore)
        self.assertNotIn('sti', body)

    def test_heartbeat_cpu_and_sequence_are_pinned(self):
        text = (ROOT / 'sched/core/sched_stress.c').read_text()
        body = text.split('static void stress_heartbeat(', 1)[1].split(
            'static void stress_worker(', 1)[0]
        begin = body.index('serial_line_begin();')
        self.assertLess(begin, body.index('cpu = qm_sched_cpu_logical_id();'))
        self.assertLess(begin, body.index('__atomic_add_fetch'))
        # Sequence increments exactly once, never the previous extra +1.
        self.assertNotIn('__ATOMIC_RELAXED) + 1U', body)

    def test_serial_scope_pins_before_slot_lookup(self):
        text = (ROOT / 'drivers/serial/serial.c').read_text()
        body = text.split('void serial_line_begin(void)', 1)[1].split(
            'void serial_line_end(void)', 1)[0]
        self.assertLess(body.index('serial_irq_save()'), body.index('serial_cpu_slot()'))


if __name__ == '__main__':
    unittest.main()
