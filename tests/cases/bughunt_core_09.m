% C9: sprintf() must not truncate at 512 bytes; absurd widths must error.
assert(length(sprintf("%100000d", 1)) == 100000)
ok = false;
try
  s = sprintf("%99999999999999999999d", 1);
catch
  ok = true;
end
assert(ok)
assert(length(sprintf("%s", "hello")) == 5)
disp('ok bughunt_core_09')
