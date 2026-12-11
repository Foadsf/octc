% bitshift rejects non-integer shifts; large integer shifts saturate to 0
ok = false; try; bitshift(1, 1.5); catch; ok = true; end; assert(ok);
ok = false; try; bitshift(1, Inf); catch; ok = true; end; assert(ok);
assert(bitshift(1, 100) == 0);
assert(bitshift(1, -100) == 0);
assert(bitshift(1, 3) == 8);
assert(bitshift(8, -1) == 4);
assert(bitshift(-1, -1) == 0);
assert(bitshift(1, 53) == 0);
disp('ok bughunt_lib_37')
