module.exports = {
  dependency: {
    platforms: {
      kepler: {
        autolink: {
          MoonlightCore: {
            libraryName: 'libMoonlightCore.so',
            linkDynamic: true,
            provider: 'application',
            components: [],
            turbomodules: ['MoonlightCore'],
          },
        },
      },
    },
  },
};
