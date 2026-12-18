{
  'variables' : {
    'no_debug': '1',
    'common_sources': [ 'addon.cc', 'PromiseDurationDistribution.cc', 'IOThreadPool.cc', 'AsyncPromiseWorker.cc', 'ThreadPool.cc', 'MediaStream.cc', 'WebRtcConnection.cc', 'OneToManyProcessor.cc', 'ExternalInput.cc', 'ExternalOutput.cc', 'SyntheticInput.cc', 'ConnectionDescription.cc'],
    'common_include_dirs' : ["<!(node -e \"require('nan')\")", '$(ERIZO_HOME)/src/erizo', '$(ERIZO_HOME)/src/third_party/webrtc-compat', '<!(node -e "process.stdout.write(require(\'path\').join(process.env.HOME, \'.local/share/licode-node26-lab/libwebrtc-prefix/include/third_party/abseil-cpp\'))")', '/usr/include/apr-1.0', '$(ERIZO_HOME)/src/erizo/handlers']
  },
  'targets': [
  {
    'target_name': 'addon',
      'sources': ['<@(common_sources)'],
      'include_dirs' : ['<@(common_include_dirs)'],
      'libraries': ['-L$(ERIZO_HOME)/build/release/erizo -L$(ERIZO_HOME)/build/release -lerizo -llicode_m159 -llog4cxx -Wl,-rpath,<(module_root_dir)/../erizo/build/release/erizo -Wl,-rpath,<(module_root_dir)/../erizo/build/release'],
      'conditions': [
        [ 'OS=="mac"', {
          'xcode_settings': {
            'GCC_ENABLE_CPP_EXCEPTIONS': 'YES',        # -fno-exceptions
            'GCC_ENABLE_CPP_RTTI': 'YES',              # -fno-rtti
            'MACOSX_DEPLOYMENT_TARGET' : '10.15',      #from MAC OS 10.7
            'OTHER_CFLAGS': ['-Qunused-arguments -Wno-deprecated -g -O3 -stdlib=libc++ -std=c++20 -DBOOST_THREAD_PROVIDES_FUTURE -DBOOST_THREAD_PROVIDES_FUTURE_CONTINUATION -DBOOST_THREAD_PROVIDES_FUTURE_WHEN_ALL_WHEN_ANY -DWEBRTC_POSIX']
          },
        }, { # OS!="mac"
          'cflags!' : ['-fno-exceptions'],
          'cflags' : ['-D__STDC_CONSTANT_MACROS'],
          'cflags_cc' : ['-Werror', '-Wall', '-Wno-error=cast-function-type', '-Wno-error=ignored-qualifiers', '-Wno-error=attributes', '-O3', '-g', '-std=c++20', '-fexceptions', '-DBOOST_THREAD_PROVIDES_FUTURE', '-DBOOST_THREAD_PROVIDES_FUTURE_CONTINUATION', '-DBOOST_THREAD_PROVIDES_FUTURE_WHEN_ALL_WHEN_ANY', '-DWEBRTC_POSIX', '-DWEBRTC_LINUX'],
          'cflags_cc!' : ['-fno-exceptions'],
          'cflags_cc!' : ['-fno-rtti']
        }],
        ]
  },
  ],
  'conditions': [
    ['no_debug!=1', {
      'targets': [
        {
          'target_name': 'addonDebug',
            'sources': ['<@(common_sources)'],
            'include_dirs' : ['<@(common_include_dirs)'],
            'libraries': ['-L$(ERIZO_HOME)/build/debug/erizo -L$(ERIZO_HOME)/build/debug -lerizo -llicode_m159 -llog4cxx -Wl,-rpath,<(module_root_dir)/../erizo/build/debug/erizo -Wl,-rpath,<(module_root_dir)/../erizo/build/debug'],
            'conditions': [
              [ 'OS=="mac"', {
                'xcode_settings': {
                  'GCC_ENABLE_CPP_EXCEPTIONS': 'YES',        # -fno-exceptions
                  'GCC_ENABLE_CPP_RTTI': 'YES',              # -fno-rtti
                  'MACOSX_DEPLOYMENT_TARGET' : '10.15',      #from MAC OS 10.7
                  'OTHER_CFLAGS': ['-Qunused-arguments -Wno-deprecated -g -stdlib=libc++ -std=c++20 -DBOOST_THREAD_PROVIDES_FUTURE -DBOOST_THREAD_PROVIDES_FUTURE_CONTINUATION -DBOOST_THREAD_PROVIDES_FUTURE_WHEN_ALL_WHEN_ANY -DWEBRTC_POSIX']
                },
              }, { # OS!="mac"
                'cflags!' : ['-fno-exceptions'],
                'cflags' : ['-D__STDC_CONSTANT_MACROS'],
                'cflags_cc' : ['-Werror', '-Wall', '-Wno-error=cast-function-type', '-Wno-error=ignored-qualifiers', '-Wno-error=attributes', '-g' , '-std=c++20', '-fexceptions', '-DBOOST_THREAD_PROVIDES_FUTURE', '-DBOOST_THREAD_PROVIDES_FUTURE_CONTINUATION', '-DBOOST_THREAD_PROVIDES_FUTURE_WHEN_ALL_WHEN_ANY', '-DWEBRTC_POSIX', '-DWEBRTC_LINUX'],
                'cflags_cc!' : ['-fno-exceptions'],
                'cflags_cc!' : ['-fno-rtti']
              }],
              ]
        }
      ],
    }],
  ],
}
