#include "vibra/report_text.hpp"

#include <array>

namespace vibra::portable::report {
namespace {

constexpr std::array<ExaminationCatalogEntry, examination_catalog_entry_count> entries = {{
    { 0, u8"\u6291\u90c1", u8"\u5173\u6ce8\u6cbb\u7597\u7fa4", true,
      u8"\u8111\u75b2\u52b3\u5ea6\u5904\u4e8e\u201c\u6ce8\u610f\u201d\u72b6\u6001\uff0c\u9700\u8981\u6301\u7eed\u7684\u7ef4\u62a4\u548c\u6cbb\u7597\uff0c\u662f\u538b\u529b\u975e\u5e38\u5927\u75b2\u52b3\u7d2f\u79ef\u7684\u72b6\u6001\u3002\u957f\u671f\u5ffd\u89c6\u5fc3\u7406\u538b\u529b\uff0c\u6ca1\u6709\u7ef4\u62a4\u5fc3\u7406\u5065\u5eb7\u5bfc\u81f4\u5931\u53bb\u5e78\u798f\u611f\u7684\u72b6\u6001\u3002\u5fc3\u60c5\u7a7a\u865a\uff0c\u611f\u60c5\u8d77\u4f0f\u5f88\u5927\u3002\u957f\u671f\u6ca1\u6709\u611f\u53d7\u8fc7\u795e\u6e05\u6c14\u723d\u7684\u72b6\u6001\u3002\u5fc3\u60c5\u5076\u5c14\u4f1a\u77ed\u6682\u597d\u8f6c\uff0c\u4f46\u662f\u7d2f\u79ef\u7684\u75b2\u52b3\u5c06\u5fc3\u60c5\u91cd\u65b0\u62fd\u5230\u65e0\u529b\u72b6\u6001\u3002\u9700\u8981\u957f\u671f\u6cbb\u7597\u3002",
      u8"\u5c06\u76ee\u6807\u5fc3\u6001\u8bbe\u4e3a\u6109\u5feb\u548c\u5e78\u798f\u72b6\u6001\uff0c\u7ed9\u81ea\u5df1\u5bfb\u627e\u5408\u9002\u7684\u8fd0\u52a8\uff0c\u5faa\u5e8f\u6e10\u8fdb\u7684\u63d0\u9ad8\u8eab\u4f53\u6d3b\u529b\u3002" },
    { 1, u8"\u65e0\u529b", u8"\u5173\u6ce8\u6cbb\u7597\u7fa4", true,
      u8"\u957f\u671f\u9ad8\u538b\u72b6\u6001\u6216\u75b2\u5026\u7684\u7d2f\u79ef\uff0c\u4f7f\u5f97\u80fd\u91cf\u3001\u79ef\u6781\u6027\u548c\u6d3b\u529b\u5ea6\u6781\u4f4e\u3002\u5bf9\u4e07\u4e8b\u5fc3\u7070\u610f\u61d2\u840e\u9761\u4e0d\u632f\u7684\u72b6\u6001\uff0c\u9700\u8981\u6301\u7eed\u7ef4\u62a4\u548c\u6cbb\u7597\u624d\u80fd\u6062\u590d\u6b63\u5e38\u3002",
      u8"\u9700\u8981\u591a\u505a\u81ea\u5df1\u559c\u6b22\u7684\u6d3b\u52a8\u3001\u64c5\u957f\u7684\u4e8b\u60c5\u63d0\u9ad8\u81ea\u4fe1\u548c\u6d3b\u529b\u63d0\u9ad8\u5927\u8111\u6d3b\u8dc3\u5ea6\u3002\u901a\u8fc7\u5408\u9002\u7684\u8fd0\u52a8\u6216\u4e1a\u4f59\u7231\u597d\u63d0\u9ad8\u8eab\u4f53\u6d3b\u529b\u5ea6\u3002" },
    { 2, u8"\u751f\u6c14\u4e0d\u5feb", u8"\u5173\u6ce8\u6cbb\u7597\u7fa4", true,
      u8"\u5fc3\u60c5\u9700\u8981\u8c03\u7406\u548c\u6cbb\u7597\u3002\u7ecf\u5e38\u4f1a\u611f\u53d7\u5230\u5fc3\u7406\u4e0d\u5b89\uff0c\u5f88\u96be\u4f53\u9a8c\u5230\u5e78\u798f\u611f\u3002\u5f88\u96be\u5766\u8bda\u8bf4\u51fa\u81ea\u6211\u5fc3\u6001\uff0c\u4f46\u662f\u88ab\u538b\u6291\u7684\u5fc3\u60c5\u53ef\u80fd\u77ac\u95f4\u7206\u53d1\u3002\u5fc3\u60c5\u4e0d\u6109\u5feb\uff0c\u96c6\u4e2d\u529b\u4e0b\u964d\uff0c\u4e0d\u80fd\u5b89\u5fc3\u505a\u5f53\u524d\u5de5\u4f5c\u3002\u60f3\u523b\u610f\u96c6\u4e2d\u7cbe\u529b\uff0c\u4e5f\u7ecf\u5e38\u4f1a\u4e8b\u4e0e\u613f\u8fdd\u53cd\u800c\u53d8\u5f97\u66f4\u52a0\u4e0d\u9002\u3002",
      u8"\u9700\u8981\u81ea\u6211\u8fdb\u884c\u8c03\u7406\uff0c\u5148\u8ba9\u81ea\u5df1\u611f\u5230\u8212\u9002\u65f6\u624d\u80fd\u611f\u5230\u5468\u8fb9\u8212\u9002\u3002\u6682\u65f6\u6e05\u7a7a\u5934\u8111\uff0c\u7559\u7ed9\u81ea\u5df1\u5145\u8db3\u7684\u7a7a\u95f4\u548c\u65f6\u95f4\uff0c\u8fdb\u884c\u81ea\u6211\u6cbb\u7597\u3002" },
    { 3, u8"\u538b\u529b", u8"\u4f11\u606f\u4fdd\u517b\u7fa4", true,
      u8"\u56e0\u81ea\u8eab\u80fd\u529b\u95ee\u9898\u5728\u5de5\u4f5c\u5b66\u4e60\u548c\u751f\u6d3b\u4e2d\u4f7f\u60c5\u7eea\u611f\u53d7\u5230\u4e00\u79cd\u538b\u529b\u72b6\u6001\uff0c\u5bf9\u538b\u529b\u975e\u5e38\u654f\u611f\uff0c\u611f\u89c9\u4e8b\u4e0e\u613f\u8fdd\uff0c\u5fc3\u60c5\u6c89\u91cd\uff0c\u7ecf\u5e38\u5904\u4e8e\u6d88\u6781\u7684\u60f3\u6cd5\u4e2d\u65e0\u6cd5\u81ea\u62d4\uff0c\u4e14\u96c6\u4e2d\u529b\u4e0b\u964d\uff0c\u5e78\u798f\u611f\u5f31\u3002",
      u8"\u591a\u770b\u559c\u5267\u7247\uff0c\u964d\u4f4e\u6b32\u671b,\u4e0d\u8981\u6500\u6bd4,\u8ba9\u751f\u6d3b\u7b80\u5355\u5316,\u77e5\u8db3\u5e38\u4e50\uff0c\u591a\u505a\u4f38\u5c55\u8fd0\u52a8\u4e0d\u4ec5\u4ec5\u53ef\u4ee5\u7f13\u89e3\u75b2\u52b3,\u8fd8\u80fd\u591f\u589e\u5f3a\u8eab\u4f53\u7075\u6d3b\u6027,\u52a0\u5927\u52a8\u4f5c\u5e45\u5ea6,\u7f13\u89e3\u538b\u529b\u3002" },
    { 4, u8"\u75b2\u5026\u72b6\u6001", u8"\u4f11\u606f\u4fdd\u517b\u7fa4", true,
      u8"\u6700\u8fd1\u611f\u89c9\u75b2\u5026\u65e0\u529b\u548c\u5fc3\u60c5\u61d2\u6563\uff0c\u5f88\u96be\u63d0\u8d77\u7cbe\u795e\u3002\u8111\u529b\u52b3\u52a8\u7e41\u91cd\u3001\u795e\u7ecf\u7cfb\u7edf\u7d27\u5f20\u7a0b\u5ea6\u8fc7\u9ad8\u6216\u957f\u65f6\u95f4\u4ece\u4e8b\u5355\u8c03\u3001\u538c\u70e6\u7684\u5de5\u4f5c\u800c\u5f15\u8d77\u7684\u7cbe\u795e\u75b2\u6020\u73b0\u8c61\u3002\u8868\u73b0\u4e3a\u5fc3\u7eea\u4e0d\u5b89\uff0c\u52a8\u673a\u4e27\u5931\uff0c\u6ce8\u610f\u4e0d\u6613\u96c6\u4e2d\uff0c\u601d\u7ef4\u8fdf\u949d\uff0c\u60c5\u7eea\u4f4e\u843d\uff0c\u5de5\u4f5c\u6548\u7387\u4e0b\u964d\uff0c\u53cd\u5e94\u65f6\u5ef6\u957f\uff0c\u5de5\u4f5c\u6b63\u786e\u7387\u964d\u4f4e\u7b49\u3002\u5176\u6301\u7eed\u53d1\u5c55\uff0c\u5c06\u5bfc\u81f4\u5934\u75db\u3001\u5934\u6655\u3001\u5931\u7720\u53ca\u5fc3\u8840\u7ba1\u7cfb\u7edf\u3001\u547c\u5438\u7cfb\u7edf\u548c\u6d88\u5316\u7cfb\u7edf\u529f\u80fd\u7d0a\u4e71\u7b49\u3002\u5176\u4ea7\u751f\u4e0e\u5de5\u4f5c\u7279\u5f81\u548c\u4e2a\u4f53\u7684\u60c5\u7eea\u56e0\u7d20\u5bc6\u5207\u76f8\u5173\uff0c\u4e5f\u4e0e\u5de5\u4f5c\u8005\u7684\u5de5\u4f5c\u6001\u5ea6\u3001\u671f\u671b\u548c\u52a8\u673a\u6709\u5173\u3002",
      u8"\u597d\u597d\u7761\u4e00\u89c9\uff0c\u5b9a\u4e00\u4e2a\u7b80\u5355\u7684\u76ee\u6807\u5faa\u5e8f\u6e10\u8fdb\u7684\u6d88\u9664\u75b2\u52b3\u3002\u591a\u505a\u4f38\u5c55\u8fd0\u52a8\uff0c\u9632\u6b62\u808c\u8089\u50f5\u76f4\u3002\u51cf\u5c0f\u5de5\u4f5c\u91cf\uff0c\u6bcf\u5929\u611f\u53d7\u4e00\u4e0b\u81ea\u5df1\u7684\u72b6\u6001\u3002" },
    { 5, u8"\u7d27\u5f20\u7126\u8651", u8"\u4f11\u606f\u4fdd\u517b\u7fa4", true,
      u8"\u73b0\u5728\u5904\u4e8e\u4e00\u79cd\u7126\u8651\u3001\u614c\u5f20\u548c\u7d27\u5f20\u60c5\u7eea\uff0c\u5e38\u5750\u5367\u4e0d\u5b89\uff0c\u7f3a\u4e4f\u5b89\u5168\u611f\u3002",
      u8"\u9002\u5ea6\u7684\u7d27\u5f20\u5bf9\u4fdd\u5b58\u4e13\u6ce8\u5ea6\u6709\u6240\u5e2e\u52a9\uff0c\u4e3a\u4e86\u4e0d\u5f71\u54cd\u60c5\u7eea\uff0c\u6700\u597d\u80fd\u591f\u4fdd\u6301\u5747\u8861\u72b6\u6001\uff0c\u7d27\u5f20\u503c\u8fc7\u4f4e\u5bb9\u6613\u4f7f\u4eba\u653e\u677e\u8b66\u60d5\uff0c\u7d27\u5f20\u503c\u8fc7\u9ad8\uff0c\u53c8\u5bb9\u6613\u5bfc\u81f4\u8ba4\u77e5\u529f\u80fd\u7684\u4e0b\u964d\uff0c\u9047\u4e8b\u5e94\u5bf9\u80fd\u529b\u4f1a\u6709\u6240\u964d\u4f4e\u3002\u5728\u65e5\u5e38\u751f\u6d3b\u4e2d\uff0c\u996e\u98df\u4e0a\u5e94\u907f\u514d\u6444\u5165\u5496\u5561\u56e0\u3001\u9152\u7cbe\u3001\u70df\u8349\u7b49\u80fd\u523a\u6fc0\u795e\u7ecf\u7684\u7269\u8d28\uff0c\u4ee5\u514d\u52a0\u5267\u7d27\u5f20\u3001\u7126\u8651\u7684\u75c7\u72b6\uff0c\u5efa\u8bae\u591a\u5403\u6c34\u679c\u3001\u852c\u83dc\u3001\u7c97\u7cae\u7b49\u98df\u7269\u3002\u5bb6\u5c5e\u9700\u8981\u5bf9\u60a3\u8005\u8fdb\u884c\u5173\u5fc3\u548c\u76d1\u7763\uff0c\u5fc5\u8981\u65f6\u8981\u6709\u4e13\u4eba\u966a\u62a4\u3002" },
    { 6, u8"\u5174\u594b", u8"\u4f11\u606f\u4fdd\u517b\u7fa4", false,
      u8"",
      u8"" },
    { 7, u8"\u6d3b\u529b", u8"\u6700\u4f73\u5747\u8861\u7fa4", true,
      u8"\u73b0\u5728\u5904\u4e8e\u4e00\u79cd\u826f\u597d\u7684\u3001\u6301\u7eed\u7684\u6d3b\u529b\u79ef\u6781\u7684\u5fc3\u7406\u72b6\u6001\u4e0e\u8fc7\u7a0b\uff0c\u8868\u73b0\u4e3a\u4e2a\u4eba\u5177\u6709\u751f\u547d\u7684\u6d3b\u529b\uff0c\u79ef\u6781\u7684\u5185\u5fc3\u4f53\u9a8c\uff0c\u826f\u597d\u7684\u793e\u4f1a\u9002\u5e94\uff0c\u80fd\u591f\u6709\u6548\u53d1\u6325\u4e2a\u4eba\u7684\u8eab\u5fc3\u6f5c\u529b\u4ee5\u53ca\u4f5c\u4e3a\u793e\u4f1a\u4e00\u5458\u7684\u79ef\u6781\u7684\u793e\u4f1a\u529f\u80fd\u3002",
      u8"\u8fd9\u65f6\u5019\u662f\u9002\u5ea6\u953b\u70bc\u7684\u597d\u65f6\u673a\uff0c\u953b\u70bc\u7684\u65f6\u5019\u8981\u5c0f\u5fc3\uff0c\u56e0\u4e3a\u592a\u591a\u7684\u6d3b\u52a8\u4f1a\u8ba9\u4f60\u5728\u665a\u4e0a\u7b4b\u75b2\u529b\u5c3d\u3002" },
    { 8, u8"\u5b89\u9759", u8"\u6700\u4f73\u5747\u8861\u7fa4", true,
      u8"\u73b0\u5728\u5904\u4e8e\u4e00\u79cd\u5185\u5fc3\u975e\u5e38\u5e73\u9759,\u5f88\u5e73\u548c\u7684\u72b6\u6001,\u4eba\u751f\u7684\u5883\u754c,\u975e\u5e38\u597d\u3002 \u5fc3\u5e73\u9759\u65f6,\u4eba\u4f1a\u4ece\u5185\u5fc3\u5fc3\u611f\u53d7\u5230\u559c\u60a6\u548c\u5feb\u4e50\u3002",
      u8"\u5982\u679c\u4f60\u60f3\u7ecf\u5e38\u4fdd\u6301\u4e00\u79cd\u5e73\u9759\u72b6\u6001\uff0c\u4f60\u5c31\u8981\u9009\u62e9\u8ba9\u81ea\u5df1\u5185\u5fc3\u5e73\u9759\u7684\u65b9\u5f0f\uff0c\u6216\u8bb8\u4f60\u7684\u65b9\u5f0f\u662f\u4e0b\u68cb\uff0c\u6216\u8bb8\u4f60\u7684\u65b9\u5f0f\u662f\u9493\u9c7c\uff0c\u6216\u8bb8\u4f60\u7684\u65b9\u5f0f\u662f\u770b\u770b\u98ce\u666f\uff0c\u4f46\u8fd9\u90fd\u662f\u5c5e\u4e8e\u4f60\u7684\u65b9\u5f0f\uff0c\u8fd9\u4e9b\u65b9\u5f0f\u80fd\u591f\u8ba9\u4f60\u66f4\u5feb\u7684\u5185\u5fc3\u5e73\u9759\u3002\u5f53\u5fc3\u60c5\u4e0d\u597d\u6216\u8005\u70e6\u8e81\u7684\u65f6\u5019\uff0c\u60f3\u60f3\u81ea\u5df1\u5f00\u5fc3\u7684\u4e8b\u60c5\uff0c\u60f3\u60f3\u54ea\u4e9b\u53ef\u4ee5\u8ba9\u4f60\u5185\u5fc3\u5e73\u9759\u3002\u5f53\u5fc3\u7406\u70e6\u8e81\u7684\u65f6\u5019\uff0c\u6697\u793a\u81ea\u5df1\u53ea\u6709\u5e73\u5fc3\u9759\u6c14\u624d\u80fd\u591f\u89e3\u51b3\u4e8b\u60c5\uff0c\u60f3\u60f3\u5f00\u5fc3\u7684\uff0c\u624d\u80fd\u591f\u8ba9\u4f60\u5fd8\u8bb0\u4e0d\u5f00\u5fc3\u7684\u65f6\u5019\uff0c\u8bb0\u4f4f\u7f8e\u597d\u65f6\u523b\u3002" },
    { 9, u8"\u5e73\u8861", u8"\u6700\u4f73\u5747\u8861\u7fa4", true,
      u8"\u73b0\u5728\u5904\u4e8e\u4e00\u79cd\u5e73\u8861\u7684\u5fc3\u5883\u3002\u611f\u89c9\u5b89\u7a33\u8212\u9002\uff0c\u65e0\u538b\u529b\u3002",
      u8"\u591a\u4e13\u6ce8\u4e8e\u81ea\u5df1\u559c\u6b22\u7684\u4e8b\u60c5\uff0c\u8d8a\u4e13\u6ce8\u5c31\u8d8a\u5feb\u4e50\uff0c\u4e13\u6ce8\u5ea6\u4e5f\u8d8a\u9ad8\u3002\u5229\u7528\u5de5\u4f5c\u7684\u95f4\u6b47\u65f6\u95f4\u3001\u8336\u4f59\u996d\u540e\u96f6\u6563\u65f6\u95f4\u505a\u4e00\u4e9b\u8f7b\u8fd0\u52a8\uff0c\u6bd4\u5982\u6563\u6b65\u3001\u6162\u8dd1\u3001\u8df3\u4ea4\u8c0a\u821e\u3001\u5065\u7f8e\u64cd\u3001\u5e7f\u573a\u821e\u7b49\u65f6\u95f4\u53ef\u957f\u53ef\u77ed\u3002\u66f4\u6709\u5229\u4e8e\u8eab\u5fc3\u5e73\u8861\u3002" },
    { 10, u8"\u6700\u4f73", u8"\u6700\u4f73\u5747\u8861\u7fa4", true,
      u8"\u73b0\u5728\u5904\u4e8e\u4e00\u79cd\u975e\u5e38\u597d\u7684\u60c5\u7eea\u72b6\u6001\uff0c\u8ba9\u4eba\u611f\u89c9\u975e\u5e38\u5feb\u4e50\u548c\u5e73\u8861\uff0c\u6b64\u65f6\u7684\u751f\u7406\u72b6\u6001\u975e\u5e38\u7a33\u5b9a\uff0c\u5bf9\u770b\u5230\u7684\u4e00\u5207\u90fd\u611f\u89c9\u5982\u6b64\u7684\u79ef\u6781\u548c\u611f\u6fc0\uff0c\u4f60\u53ef\u4ee5\u671f\u5f85\u4e00\u4e2a\u5feb\u4e50\u5e73\u9759\u548c\u4ee4\u4eba\u632f\u594b\u7684\u4e00\u5929\u3002",
      u8"\u6bcf\u5929\u7ba1\u7406\u597d\u81ea\u5df1\u7684\u5fc3\u6001\uff0c\u7ee7\u7eed\u7ef4\u6301\u8be5\u72b6\u6001\uff0c\u575a\u6301\u953b\u70bc\u8eab\u4f53\u3002" },
}};

}  // namespace

const ExaminationCatalogEntry* examination_catalog_entry(int class_id) noexcept {
    if (class_id < 0 || static_cast<std::size_t>(class_id) >= entries.size()) {
        return nullptr;
    }
    return &entries[static_cast<std::size_t>(class_id)];
}

namespace {

using derived::EmotionalVariationState;

constexpr std::array<EmotionalVariationTextEntry, emotional_variation_text_entry_count>
    emotional_variation_entries = {{
        { EmotionalVariationState::Unknown, false, u8"", u8"" },
        { EmotionalVariationState::VeryLow, true,
          u8"\u975E\u5E38\u4F4E",
          u8"\u60C5\u7EEA\u53D8\u5316\u975E\u5E38\u4F4E\uFF0C\u9700\u8981\u6539\u5584\u3002" },
        { EmotionalVariationState::VeryStable, true,
          u8"\u975E\u5E38\u7A33\u5B9A",
          u8"\u975E\u5E38\u7A33\u5B9A\u7684\u60C5\u7EEA\u53D8\u5316\u3002" },
        { EmotionalVariationState::Stable, true,
          u8"\u7A33\u5B9A\u7684",
          u8"\u7A33\u5B9A\u548C\u6B63\u5E38\u7684\u60C5\u7EEA\u72B6\u6001\u3002" },
        { EmotionalVariationState::Unstable, true,
          u8"\u4E0D\u7A33\u5B9A",
          u8"\u60C5\u7EEA\u53D8\u5316\u8F83\u5927\uFF0C\u60C5\u7EEA\u72B6\u6001\u4E0D\u7A33\u5B9A\u3002" },
        { EmotionalVariationState::VeryUnstable, true,
          u8"\u975E\u5E38\u4E0D\u7A33\u5B9A",
          u8"\u60C5\u7EEA\u53D8\u5316\u5F88\u5927\uFF0C\u975E\u5E38\u4E0D\u7A33\u5B9A\u3002" },
    }};

}  // namespace

const EmotionalVariationTextEntry* emotional_variation_text_entry(
    EmotionalVariationState state) noexcept {
    for (const auto& entry : emotional_variation_entries) {
        if (entry.state == state) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<PsychFactorTitleEntry, psych_factor_title_entry_count>
    psych_factor_titles = {{
        { 0, u8"\u653B\u51FB\u6027" },
        { 1, u8"\u538B\u529B" },
        { 2, u8"\u4E0D\u5B89" },
        { 3, u8"\u6000\u7591" },
        { 4, u8"\u5E73\u8861" },
        { 5, u8"\u81EA\u4FE1" },
        { 6, u8"\u80FD\u91CF" },
        { 7, u8"\u81EA\u6211\u8C03\u8282" },
        { 8, u8"\u6291\u5236" },
        { 9, u8"\u795E\u7ECF\u8D28" },
        { 10, u8"\u6291\u90C1" },
        { 11, u8"\u5E78\u798F" },
    }};

using derived::PsychFactorState;

constexpr std::array<PsychFactorJudgeTextEntry, psych_factor_judge_text_entry_count>
    psych_factor_judges = {{
        { PsychFactorState::Unknown, false, u8"" },
        { PsychFactorState::Low, true, u8"\u4F4E" },
        { PsychFactorState::Normal, true, u8"\u6B63\u5E38" },
        { PsychFactorState::High, true, u8"\u9AD8" },
    }};

}  // namespace

const PsychFactorTitleEntry* psych_factor_title_entry(int factor_index) noexcept {
    if (factor_index < 0
        || static_cast<std::size_t>(factor_index) >= psych_factor_titles.size()) {
        return nullptr;
    }
    return &psych_factor_titles[static_cast<std::size_t>(factor_index)];
}

const PsychFactorJudgeTextEntry* psych_factor_judge_text_entry(
    PsychFactorState state) noexcept {
    for (const auto& entry : psych_factor_judges) {
        if (entry.state == state) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

using derived::ConcentrationState;
using derived::FatigueState;
using derived::VitalityState;

constexpr std::array<BrainFatigueStateTextEntry, brain_fatigue_state_text_entry_count>
    brain_fatigue_state_texts = {{
        { FatigueState::Attention, true, u8"\u5173\u6CE8" },
        { FatigueState::Fatigue, true, u8"\u75B2\u52B3" },
        { FatigueState::Healthy, true, u8"\u5065\u5EB7" },
        { FatigueState::Excellent, true, u8"\u6781\u4F73" },
        { FatigueState::Unknown, false, u8"" },
    }};

constexpr std::array<VitalityStateTextEntry, vitality_state_text_entry_count>
    vitality_state_texts = {{
        { VitalityState::Unknown, false, u8"" },
        { VitalityState::Low, true, u8"\u4F4E" },
        { VitalityState::Normal, true, u8"\u6B63\u5E38" },
        { VitalityState::High, true, u8"\u9AD8" },
    }};

constexpr std::array<ConcentrationStateTextEntry, concentration_state_text_entry_count>
    concentration_state_texts = {{
        { ConcentrationState::Unknown, false, u8"" },
        { ConcentrationState::Low, true, u8"\u4F4E" },
        { ConcentrationState::Normal, true, u8"\u6B63\u5E38" },
        { ConcentrationState::High, true, u8"\u9AD8" },
    }};

}  // namespace

const BrainFatigueStateTextEntry* brain_fatigue_state_text_entry(
    FatigueState state) noexcept {
    for (const auto& entry : brain_fatigue_state_texts) {
        if (entry.state == state) {
            return &entry;
        }
    }
    return nullptr;
}

const VitalityStateTextEntry* vitality_state_text_entry(VitalityState state) noexcept {
    for (const auto& entry : vitality_state_texts) {
        if (entry.state == state) {
            return &entry;
        }
    }
    return nullptr;
}

const ConcentrationStateTextEntry* concentration_state_text_entry(
    ConcentrationState state) noexcept {
    for (const auto& entry : concentration_state_texts) {
        if (entry.state == state) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<StateOfMindPleasureMetadataEntry,
                     state_of_mind_pleasure_metadata_entry_count>
    state_of_mind_pleasure_metadata = {{
        { StateOfMindPleasureAxis::Pleasure, u8"\u6109\u60A6\u6027", 0, 100, 20 },
        { StateOfMindPleasureAxis::Stability, u8"\u7A33\u5B9A\u6027", 0, 100, 20 },
    }};

constexpr std::array<MindDistributionExplanationEntry,
                     mind_distribution_explanation_entry_count>
    mind_distribution_explanations = {{
        {
            u8"\u5206\u5E03\u66F2\u7EBF\u89E3\u91CA",
            u8"\u5728\u65E0\u6742\u5FF5\u7684\u5B89\u9759\u72B6\u6001\u65F6\uFF0C\u5FC3\u6001\u5206\u5E03\u5448\u73B0\u949F\u5F62\u9AD8\u65AF\u6B63\u6001\u5206\u5E03\u3002\u76F8\u6BD4\u6B63\u6001\u5206\u5E03\u51FA\u73B0\u53CC\u5CF0\u5206\u5E03\u65F6\uFF0C\u8868\u660E\u6742\u5FF5\u591A\u6709\u6291\u90C1\u75C7\u72B6\u3002\u6D3B\u529B\u4F4E\u65F6\u5206\u5E03\u56FE\u5411\u5DE6\u504F\u79FB\uFF0C\u6D3B\u529B\u9AD8\u65F6\u5411\u53F3\u504F\u79FB\u3002\u5FC3\u6001\u5206\u5E03\u56FE\u8D8A\u8D8B\u8FD1\u7EA2\u8272\u6807\u51C6\u7EBF\uFF0C\u8868\u660E\u5904\u4E8E\u6700\u4F73\u7684\u5FC3\u6001\u3002",
        },
    }};

}  // namespace

const StateOfMindPleasureMetadataEntry* state_of_mind_pleasure_metadata_entry(
    StateOfMindPleasureAxis axis) noexcept {
    for (const auto& entry : state_of_mind_pleasure_metadata) {
        if (entry.axis == axis) {
            return &entry;
        }
    }
    return nullptr;
}

const MindDistributionExplanationEntry* mind_distribution_explanation_entry(
    std::size_t index) noexcept {
    if (index >= mind_distribution_explanations.size()) {
        return nullptr;
    }
    return &mind_distribution_explanations[index];
}

namespace {

constexpr std::array<BrainFatigueCurveAnnotationEntry,
                     brain_fatigue_curve_annotation_entry_count>
    brain_fatigue_curve_annotations = {{
        { BrainFatigueCurveAnnotationKind::DefBrainCurve, u8"DefBrainCurve",
          u8"\u8111\u75B2\u52B3\u5EA6", u8"%" },
        { BrainFatigueCurveAnnotationKind::DefEnergyCurve, u8"DefEnergyCurve",
          u8"\u80FD\u91CF(kcal/min)", u8"\u60C5\u7EEA\u53D8\u5316(%)" },
    }};

}  // namespace

const BrainFatigueCurveAnnotationEntry* brain_fatigue_curve_annotation_entry(
    BrainFatigueCurveAnnotationKind kind) noexcept {
    for (const auto& entry : brain_fatigue_curve_annotations) {
        if (entry.kind == kind) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<IEChangeCurveAnnotationEntry,
                     ie_change_curve_annotation_entry_count>
    ie_change_curve_annotations = {{
        { IEChangeCurveAnnotationKind::ECurve, u8"E_Curve",
          u8"\u80FD\u91CF\u53D8\u5316\u91CF(E)", u8"t(s)",
          u8"\u80FD\u91CFE(kcal/min)" },
        { IEChangeCurveAnnotationKind::ICurve, u8"I_Curve",
          u8"\u60C5\u7EEA\u53D8\u5316\u91CF(I)", u8"t(s)",
          u8"\u60C5\u7EEA\u53D8\u5316I(%)" },
    }};

}  // namespace

const IEChangeCurveAnnotationEntry* ie_change_curve_annotation_entry(
    IEChangeCurveAnnotationKind kind) noexcept {
    for (const auto& entry : ie_change_curve_annotations) {
        if (entry.kind == kind) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<IECorrelationAnnotationEntry,
                     ie_correlation_annotation_entry_count>
    ie_correlation_annotations = {{
        {
            u8"I-E\u76F8\u5173\u6027",
            u8"average",
            u8"\u5E73\u5747\u503C",
            u8"Curve",
            u8"t(s)",
        },
    }};

}  // namespace

const IECorrelationAnnotationEntry* ie_correlation_annotation_entry(
    std::size_t index) noexcept {
    if (index >= ie_correlation_annotations.size()) {
        return nullptr;
    }
    return &ie_correlation_annotations[index];
}

namespace {

constexpr std::array<DefCurveAnnotationEntry, def_curve_annotation_entry_count>
    def_curve_annotations = {{
        { DefCurveAnnotationKind::Vitality, u8"Vitality", u8"DefCurve",
          u8"\u6D3B\u529B\u5EA6", u8"%" },
        { DefCurveAnnotationKind::Concentration, u8"Concentration", u8"DefCurve",
          u8"\u6CE8\u610F\u529B", u8"%" },
    }};

}  // namespace

const DefCurveAnnotationEntry* def_curve_annotation_entry(
    DefCurveAnnotationKind kind) noexcept {
    for (const auto& entry : def_curve_annotations) {
        if (entry.kind == kind) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<BrainFatigueFieldAnnotationEntry,
                     brain_fatigue_field_annotation_entry_count>
    brain_fatigue_field_annotations = {{
        { BrainFatigueFieldAnnotationKind::State, u8"State",
          u8"\u8111\u75B2\u52B3\u72B6\u6001" },
        { BrainFatigueFieldAnnotationKind::Level, u8"Level",
          u8"\u8111\u75B2\u52B3\u5EA6" },
        { BrainFatigueFieldAnnotationKind::Information, u8"Information",
          u8"\u60C5\u7EEA" },
        { BrainFatigueFieldAnnotationKind::Energy, u8"Energy",
          u8"\u80FD\u91CF" },
    }};

}  // namespace

const BrainFatigueFieldAnnotationEntry* brain_fatigue_field_annotation_entry(
    BrainFatigueFieldAnnotationKind kind) noexcept {
    for (const auto& entry : brain_fatigue_field_annotations) {
        if (entry.kind == kind) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<MindDistributionHeadingAnnotationEntry,
                     mind_distribution_heading_annotation_entry_count>
    mind_distribution_heading_annotations = {{
        { MindDistributionHeadingAnnotationKind::Section, u8"MindDistribution",
          u8"\u5FC3\u6001\u5206\u5E03" },
        { MindDistributionHeadingAnnotationKind::DistributionCurve,
          u8"DistributionCurve",
          u8"\u5FC3\u6001\u5206\u5E03\u66F2\u7EBF" },
        { MindDistributionHeadingAnnotationKind::BaseCurve, u8"BaseCurve",
          u8"\u57FA\u51C6\u66F2\u7EBF" },
    }};

}  // namespace

const MindDistributionHeadingAnnotationEntry* mind_distribution_heading_annotation_entry(
    MindDistributionHeadingAnnotationKind kind) noexcept {
    for (const auto& entry : mind_distribution_heading_annotations) {
        if (entry.kind == kind) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<StateOfMindHeadingAnnotationEntry,
                     state_of_mind_heading_annotation_entry_count>
    state_of_mind_heading_annotations = {{
        { u8"StateOfMind", u8"\u7CBE\u795E\u72B6\u6001" },
    }};

}  // namespace

const StateOfMindHeadingAnnotationEntry* state_of_mind_heading_annotation_entry(
    std::size_t index) noexcept {
    return index < state_of_mind_heading_annotations.size()
               ? &state_of_mind_heading_annotations[index]
               : nullptr;
}

namespace {

constexpr std::array<VitalityConcentrationHeadingAnnotationEntry,
                     vitality_concentration_heading_annotation_entry_count>
    vitality_concentration_heading_annotations = {{
        { VitalityConcentrationHeadingAnnotationKind::Vitality, u8"Vitality",
          u8"\u6D3B\u529B\u5EA6" },
        { VitalityConcentrationHeadingAnnotationKind::Concentration,
          u8"Concentration", u8"\u6CE8\u610F\u529B" },
    }};

}  // namespace

const VitalityConcentrationHeadingAnnotationEntry*
vitality_concentration_heading_annotation_entry(
    VitalityConcentrationHeadingAnnotationKind kind) noexcept {
    for (const auto& entry : vitality_concentration_heading_annotations) {
        if (entry.kind == kind) {
            return &entry;
        }
    }
    return nullptr;
}

namespace {

constexpr std::array<IEChangeCommentAnnotationEntry,
                     ie_change_comment_annotation_entry_count>
    ie_change_comment_annotations = {{
        { u8"Comment", u8"\u5907\u6CE8" },
    }};

}  // namespace

const IEChangeCommentAnnotationEntry* ie_change_comment_annotation_entry(
    std::size_t index) noexcept {
    return index < ie_change_comment_annotations.size()
               ? &ie_change_comment_annotations[index]
               : nullptr;
}

}  // namespace vibra::portable::report
