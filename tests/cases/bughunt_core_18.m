% C18: ranges / indices with huge, NaN or non-integer values must error
% instead of silently wrapping through an unchecked cast.
ok = false;
try
  r = 1:1e19;
catch
  ok = true;
end
assert(ok)
ok = false;
try
  x = 1:5;
  y = x(1e20);
catch
  ok = true;
end
assert(ok)
ok = false;
try
  x = 1:5;
  y = x(NaN);
catch
  ok = true;
end
assert(ok)
assert(isequal(1:5, [1 2 3 4 5]))
disp('ok bughunt_core_18')
