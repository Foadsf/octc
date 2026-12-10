% C53: interp1 errors on duplicate x (all methods) and on left/right
ok = false;
try
  interp1([1 1 2], [1 2 3], 1.5);
catch
  ok = true;
end
assert(ok);
ok = false;
try
  interp1([1 2 3], [1 2 3], 0, 'linear', 'left');
catch
  ok = true;
end
assert(ok);
assert(interp1([1 2 3], [10 20 30], 2.5) == 25);
disp('ok bughunt_lib_53')
