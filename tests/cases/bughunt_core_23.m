% C23: chained assignment through a cell index containing end errors
% cleanly instead of crashing.
C = {10 20 30};
ok = false;
try
  C{{1}}(end) = 99;
catch
  ok = true;
end
assert(ok)
assert(C{1} == 10)
disp('ok bughunt_core_23')
