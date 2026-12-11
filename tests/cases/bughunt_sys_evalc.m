s = evalc('disp(42)');
assert(all(s == ['42' char(10)]));
s = evalc('disp("outer1"); t = evalc(''disp("inner")''); disp("outer2"); disp(t)');
assert(strcmp(s, sprintf('outer1\nouter2\ninner\n\n')));
s = evalc('a = evalc(''disp(1)''); b = evalc(''disp(2)''); fprintf("%s|%s", a, b)');
assert(strcmp(s, sprintf('1\n|2\n')));
disp('ok bughunt_sys_evalc');
