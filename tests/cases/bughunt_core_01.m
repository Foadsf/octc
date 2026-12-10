% C1: zeros() with dimensions whose product overflows 64 bits must error.
ok = false;
try
  z = zeros(4294967296, 4294967296);
catch
  ok = true;
end
assert(ok)
disp('ok bughunt_core_01')
