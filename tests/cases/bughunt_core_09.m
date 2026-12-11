% C9: sprintf() must not truncate at 512 bytes; a literal width that
% overflows int yields an empty result in Octave (no error), while a
% '*' width above INT_MAX errors.
assert(length(sprintf("%100000d", 1)) == 100000)
assert(length(sprintf("%10000001d", 1)) == 10000001)
assert(isempty(sprintf("%99999999999999999999d", 1)))
ok = false;
try
  s = sprintf("%*d", 9999999999, 1);
catch
  ok = true;
end
assert(ok)
assert(length(sprintf("%s", "hello")) == 5)
disp('ok bughunt_core_09')
