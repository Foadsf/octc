% C37: bitshift rejects non-integer / huge shifts
ok = false;
try
  bitshift(1, 1.5);
catch
  ok = true;
end
assert(ok);
ok = false;
try
  bitshift(1, 1e20);
catch
  ok = true;
end
assert(ok);
ok = false;
try
  bitshift(1, -1e20);
catch
  ok = true;
end
assert(ok);
assert(bitshift(1, 3) == 8);
assert(bitshift(8, -1) == 4);
disp('ok bughunt_lib_37')
