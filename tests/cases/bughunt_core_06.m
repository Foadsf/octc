% C6: reshape() with dimensions whose product overflows 64 bits must error.
ok = false;
try
  x = reshape([], 4611686018427387904, 4);
catch
  ok = true;
end
assert(ok)
assert(isequal(reshape(1:4, 2, 2), [1 3; 2 4]))
disp('ok bughunt_core_06')
