Module['arguments'] = [
    '-nographic', '-m', '256M', '-accel', 'tcg,tb-size=500',
    '-machine', 'virt', '-bios', 'none',
    '-kernel', '/pack/hello.elf',
    '-nic', 'none',
];
