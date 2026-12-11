% C5: zeros() rejects non-integer / non-finite dims; negative dims are
% treated as zero (Octave behaviour); "like" uses the prototype, and a
% char prototype (including a class-name string) is an error.
ok = false;
try
  z = zeros(2.9);
catch
  ok = true;
end
assert(ok)
assert(isequal(size(zeros(-3)), [0 0]))
assert(strcmp(class(zeros(2, 2, "like", int8(1))), "int8"))
ok = false;
try
  z = zeros(2, 2, "like", "double");
catch
  ok = true;
end
assert(ok)
ok = false;
try
  z = zeros(2, 2, "like", 'a');
catch
  ok = true;
end
assert(ok)
disp('ok bughunt_core_05')
