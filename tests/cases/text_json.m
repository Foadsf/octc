% string, path, environment, base64 and JSON helpers (self-contained)
printf('%d ', startsWith('hello', 'he'), startsWith('hello', 'lo'), endsWith('hello', 'lo'), endsWith('hello', 'he')); printf('\n');
printf('%d ', startsWith({'abc', 'xbc', 'ab'}, 'ab')); printf('\n');
printf('%d ', startsWith({'abc', 'xbc', 'ab'}, {'x', 'ab'})); printf('\n');
printf('%d ', startsWith('ABC', 'ab', 'IgnoreCase', true), startsWith('ABC', 'ab')); printf('\n');
printf('%d ', endsWith({'abc'; 'xbc'; 'ab'}, 'bc')); printf('\n');
try
  startsWith(1, 'a');
catch err
  printf('%s\n', err.message);
end
try
  startsWith('a', 1);
catch err
  printf('%s\n', err.message);
end
try
  startsWith('a', 'b', 'foo', 1);
catch err
  printf('%s\n', err.message);
end
disp(regexptranslate('escape', 'a.b*c[d]'))
disp(regexptranslate('wildcard', '*.m?'))
try
  regexptranslate('foo', 'a');
catch err
  printf('%s\n', err.message);
end
printf('%d\n', strncmpi('ABC', 'abd', 2));
printf('%d %d\n', is_absolute_filename('/a'), is_absolute_filename('a'));
printf('%d %d\n', is_rooted_relative_filename('./a'), is_rooted_relative_filename('a'));
setenv('OCTC_TEST_VAR', '5');
printf('%s\n', getenv('OCTC_TEST_VAR'));
x = unsetenv('OCTC_TEST_VAR');
printf('%d %d\n', x, isempty(getenv('OCTC_TEST_VAR')));
putenv('OCTC_TEST_VAR2', 'seven');
printf('%s\n', getenv('OCTC_TEST_VAR2'));
disp(base64_encode(uint8('hello')))
disp(base64_encode([1 2 3]))
disp(base64_encode(single(1)))
disp(base64_decode(base64_encode([1 2 3])))
try
  base64_decode('AAAA');
catch err
  printf('%s\n', err.message);
end
try
  base64_encode('a');
catch err
  printf('%s\n', err.message);
end
% JSON
disp(jsonencode(struct('a', 1, 'b', 'x', 'c', [1 2 3])))
disp(jsonencode({1, 'two', [3 4], true}))
disp(jsonencode([1 2; 3 4]))
disp(jsonencode([1.5 NaN Inf]))
disp(jsonencode([1.5 NaN Inf], 'ConvertInfAndNaN', false))
disp(jsonencode(struct('name', {'x', 'y'}, 'v', {1, 2})))
disp(jsonencode(struct('a', {{}})))
disp(jsonencode(struct('p', struct('q', 0.1))))
disp(jsonencode(struct('a', 1, 'b', [1 2]), 'PrettyPrint', true))
disp(jsonencode(1/3))
disp(jsonencode(1e-10))
disp(jsonencode(123456.789))
disp(jsonencode("quote\" back\\ tab\t nl\n"))
s = jsondecode('{"a":1,"b":[1,2,3],"c":{"d":"text"},"e":[{"f":1},{"f":2}],"g":null,"h":true,"1x":5}');
printf('%d %s %s\n', s.a, mat2str(s.b), s.c.d);
printf('%d %d %d\n', numel(s.e), s.e(2).f, isempty(s.g));
printf('%d %d\n', s.h, s.x1x);
m = jsondecode('[[1,2],[3,4],[5,6]]');
printf('%s\n', mat2str(m));
c = jsondecode('[1,"a",true]');
printf('%s ', class(c), class(c{1}), class(c{2}), class(c{3})); printf('\n');
v = jsondecode('[1,null,3]');
printf('%s\n', mat2str(v));
try
  jsondecode('[1,2');
catch err
  printf('%s\n', err.message);
end
try
  jsondecode('{"a":}');
catch err
  printf('%s\n', err.message);
end
t = jsondecode(jsonencode(struct('k', {'p', 'q'}, 'n', {10, 20})));
printf('%d %s\n', t(2).n, t(1).k);