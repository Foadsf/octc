% C52: filter rejects a wrong-size zi; correct zi still works
ok = false;
try
  filter(1, [1 0.5], [1 2 3], [1 2 3]);
catch
  ok = true;
end
assert(ok);
[y, zf] = filter(1, [1 0.5], [1 2 3], [0]);
assert(isequal(y, [1 1.5 2.25]));
disp('ok bughunt_lib_52')
