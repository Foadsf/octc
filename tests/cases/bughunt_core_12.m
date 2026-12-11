% C12: assert(cond, msg) is the condition form only for logical cond and
% char msg; otherwise it is observed-vs-expected.
ok = false;
try
  assert(1, "x");
catch
  ok = true;
end
assert(ok)
assert(true, "msg")
assert(1, 1)
assert([1 2], [1 2])
ok = false;
try
  assert("a", "c");
catch
  ok = true;
end
assert(ok)
disp('ok bughunt_core_12')
