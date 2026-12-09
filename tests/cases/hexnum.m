% num2hex / hex2num
a = num2hex ([1 -2; pi Inf])
num2hex (single (1.5))
num2hex (int16 ([-1 300]))
num2hex (uint8 (7))
num2hex ('a')
c = num2hex ([1 2], 'cell')
size (num2hex ([]))
x = hex2num ('4005bf0a8b145769');
printf ('%.15g\n', x);
hex2num (['4005'; '3ff0'])
hex2num ({'40', 'c0'})
size (hex2num ({'40'; 'c0'}))
hex2num ('3fc0', 'single')
class (hex2num ('3fc0', 'single'))
hex2num ('ff', 'int8')
hex2num ('41', 'char')
isequal (hex2num (num2hex ([0.1 -7e-300 NaN])), [0.1; -7e-300; NaN]) || all (isnan (hex2num (num2hex (NaN))))
try, num2hex (1+2i), catch err, disp (err.message), end
try, num2hex ({1}), catch err, disp (err.message), end
try, num2hex (true), catch err, disp (err.message), end
try, hex2num ('4005bf0a8b145769aa'), catch err, disp (err.message), end
try, hex2num ('zz'), catch err, disp (err.message), end
try, hex2num ('41', 'foo'), catch err, disp (err.message), end
