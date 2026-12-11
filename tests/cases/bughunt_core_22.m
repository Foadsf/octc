% C22: a failed nested struct assignment leaves the original value intact.
s = struct("a", 1);
ok = false;
try
  s.a.b = 2;
catch
  ok = true;
end
assert(ok)
assert(s.a == 1)
disp('ok bughunt_core_22')
