c = num2hex([1 2], 'cell');
assert(iscell(c));
assert(all(c{1} == '3ff0000000000000'));
assert(all(c{2} == '4000000000000000'));
assert(all(num2hex(1) == '3ff0000000000000'));
disp('ok bughunt_str_num2hex');
