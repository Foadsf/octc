s = evalc('disp(42)');
assert(all(s == ['42' char(10)]));
disp('ok bughunt_sys_evalc');
